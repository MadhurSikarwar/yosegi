# Checks an installer before it is published, or after it was downloaded: its checksum, every file in it, and its signatures.
# Usage: powershell -ExecutionPolicy Bypass -File scripts\verify.ps1 YosegiSetup.exe [-Sha256 digits] [-Unsigned]
#   -Sha256 is the checksum from the text of the release. Without it, the file beside the installer is used.
#   -Unsigned accepts that there is no signature. Without it, only a signature that this computer trusts will do.
# With the source of the same commit around it, the script also compares what was packed with what is in there.
param([Parameter(Mandatory, Position = 0)][string]$Setup, [string]$Sha256, [switch]$Unsigned)
$ErrorActionPreference = 'Stop'; $script:bad = 0; $root = Split-Path $PSScriptRoot; $Setup = (Resolve-Path $Setup).Path
function Say([string]$what, [bool]$ok, $info = '') { if ($ok) { "ok   $what" } else { $script:bad++; "FAIL $what$(if ($info) { "  [$info]" })" } }
function Sha([byte[]]$b) { (([Security.Cryptography.SHA256]::Create().ComputeHash($b) | ForEach-Object { $_.ToString('x2') }) -join '') }
function Signature([string]$file, [string]$name) {
    $s = Get-AuthenticodeSignature $file; if ($s.Status -eq 'Valid') { "ok   $name is signed by $($s.SignerCertificate.Subject)"; if (-not $s.TimeStamperCertificate) { $script:bad++; "FAIL $name has no signed time, so its signature ends with the certificate" }; return }
    if ($s.Status -eq 'NotSigned') { if ($Unsigned) { "--   $name is not signed" } else { $script:bad++; "FAIL $name is not signed" }; return }
    $script:bad++; "FAIL the signature of $name is no good: $($s.Status)" # also one that nobody trusts, such as a certificate that somebody made for themselves
}

$all = [IO.File]::ReadAllBytes($Setup); $mine = Sha $all; $beside = "$Setup.sha256"
if (-not $Sha256 -and (Test-Path $beside)) { $Sha256 = ((Get-Content $beside -Raw).Trim() -split '\s+')[0] }
if ($Sha256) { Say 'the checksum is the one that was published' ($mine -eq $Sha256.Trim().ToLower()) $mine } else { $script:bad++; 'FAIL there is no checksum to compare with' }
Signature $Setup (Split-Path $Setup -Leaf)

# The archive lies at the end, or in front of the signature, whose place the header of the program tells.
$end = $all.Length; $head = [BitConverter]::ToInt32($all, 0x3c); $wide = [BitConverter]::ToUInt16($all, $head + 24) -eq 0x20b; $at = [BitConverter]::ToUInt32($all, $head + 24 + $(if ($wide) { 112 } else { 96 }) + 32); if ($at -gt 0 -and $at -lt $end) { $end = [int]$at }
$mark = [Text.Encoding]::ASCII.GetString($all, $end - 8, 8); $size = [BitConverter]::ToInt64($all, $end - 16); if ($mark -ne 'YOSEGI02' -or $size -le 0 -or $size -gt $end - 48) { 'FAIL there is no archive in it'; exit 1 }
$data = [byte[]]::new($size); [Array]::Copy($all, $end - 48 - $size, $data, 0, $size); $want = (($all[($end - 48)..($end - 17)] | ForEach-Object { $_.ToString('x2') }) -join ''); Say 'the archive is whole' ((Sha $data) -eq $want)

$tmp = Join-Path ([IO.Path]::GetTempPath()) ('yosegi-verify-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); New-Item -ItemType Directory $tmp | Out-Null
try {
    Add-Type -AssemblyName System.IO.Compression; $a = [IO.Compression.ZipArchive]::new([IO.MemoryStream]::new($data)); $have = @{}
    foreach ($e in $a.Entries) { $m = [IO.MemoryStream]::new(); $s = $e.Open(); $s.CopyTo($m); $s.Dispose(); $have[$e.FullName] = $m.ToArray() }; $a.Dispose()
    # What the provenance says is in it, and nothing else.
    $from = [IO.Path]::ChangeExtension($Setup, 'provenance.json')
    if (Test-Path $from) {
        $p = Get-Content $from -Raw | ConvertFrom-Json; Say 'the provenance is about this file' ($p.setup.sha256 -eq $mine); $named = @{}; foreach ($f in $p.files) { $named[$f.name] = $f }
        Say 'it names every file' ((@($have.Keys | Sort-Object) -join '|') -eq (@($named.Keys | Sort-Object) -join '|')) (@($have.Keys | Sort-Object) -join ', '); foreach ($n in $have.Keys | Sort-Object) { Say "$n is the file it names" ($named.ContainsKey($n) -and $named[$n].sha256 -eq (Sha $have[$n]) -and $named[$n].size -eq $have[$n].Length) }
        "     version $($p.version), commit $($p.commit)$(if ($p.changed) { ', WITH CHANGES THAT ARE NOT IN IT' }), $($p.compiler)"; if ($p.changed) { $script:bad++ }
    } else { $script:bad++; 'FAIL there is no provenance beside it' }
    foreach ($n in 'Yosegi.exe', 'Remove Yosegi.exe') { if ($have.ContainsKey($n)) { $x = Join-Path $tmp $n; [IO.File]::WriteAllBytes($x, $have[$n]); Signature $x $n } else { $script:bad++; "FAIL $n is missing" } }
    # The scripts and lists that it installs are those of the source. Those for Linux and macOS stay out of it.
    if ((Test-Path "$root\helper") -and (Test-Path "$root\docs\sbom.cdx.json")) {
        $others = @(Get-ChildItem "$root\helper" -File | Where-Object Name -match '(\.sh|-(linux|mac)\.txt)$'); foreach ($f in $others) { Say "helper/$($f.Name) is not in it, as it is for another system" (-not $have.ContainsKey("helper/$($f.Name)")) }
        foreach ($f in Get-ChildItem "$root\helper" -File | Where-Object { $_.Name -match '\.(py|ps1|txt)$' -and $_.Name -notin $others.Name }) { $n = "helper/$($f.Name)"; Say "$n is that of the source" ($have.ContainsKey($n) -and (Sha $have[$n]) -eq (Sha ([IO.File]::ReadAllBytes($f.FullName)))) }
        # Every checksum that is used to download something is in the list of parts, and the other way round.
        $bom = Get-Content "$root\docs\sbom.cdx.json" -Raw | ConvertFrom-Json; $known = @($bom.components | ForEach-Object { $_.hashes | ForEach-Object content; $_.properties | ForEach-Object value }) | Where-Object { $_ -match '^[0-9a-f]{64}$' } | Sort-Object -Unique
        function Sums([string]$text) { [regex]::Matches($text, '(?<![0-9a-f])[0-9a-f]{64}(?![0-9a-f])') | ForEach-Object Value }
        $used = @(foreach ($n in $have.Keys | Where-Object { $_ -like 'helper/*' }) { Sums ([Text.Encoding]::UTF8.GetString($have[$n])) }) | Sort-Object -Unique; $missing = @($used | Where-Object { $_ -notin $known })
        Say "the $($used.Count) checksums of what it downloads are in the list of parts" ($used.Count -gt 0 -and $missing.Count -eq 0) ($missing -join ', ')
        $every = @($used; foreach ($f in $others) { Sums ([IO.File]::ReadAllText($f.FullName)) }) | Sort-Object -Unique
        Say "the list names nothing that no system downloads, and leaves nothing out" ((@($known) -join '|') -eq (@($every) -join '|')) "$(@($known).Count) in the list, $(@($every).Count) used"
    }
}
finally { Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue }
if ($bad) { "$bad PROBLEMS"; exit 1 }; 'all of it is right'; exit 0
