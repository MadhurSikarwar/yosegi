# Installs, upgrades, breaks off, signs and removes Yosegi, on a computer that is thrown away afterwards. It changes the registry and the desktop, so it only runs where CI is set.
# Usage: installer.ps1 folder-with-the-built-programs
param([Parameter(Mandatory)][string]$Built)
$ErrorActionPreference = 'Stop'; if (-not $env:CI) { throw 'This installs and removes Yosegi for real. It only runs in CI.' }
$root = Split-Path $PSScriptRoot; $work = Join-Path $(if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { $env:TEMP }) ('yosegi-install-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); New-Item -ItemType Directory $work | Out-Null; $script:bad = 0
function Check([string]$what, [bool]$ok, $info = '') { if ($ok) { "ok   $what" } else { $script:bad++; "FAIL $what  [$info]" } }
function Run([string]$exe, [string]$with) { $p = Start-Process $exe $with -PassThru -Wait; $p.ExitCode }
function Tree([string]$d) { if (Test-Path $d) { (Get-ChildItem $d -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($d.Length + 1) + ' ' + (Get-FileHash $_.FullName).Hash } | Sort-Object) -join "`n" } }
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Yosegi'; $links = (Join-Path ([Environment]::GetFolderPath('Desktop')) 'Yosegi.lnk'), (Join-Path ([Environment]::GetFolderPath('Programs')) 'Yosegi.lnk')

# The same programs give the same installer.
foreach ($n in 'a', 'b') { New-Item -ItemType Directory "$work\$n" | Out-Null; & "$root\scripts\package.ps1" -Built $Built -Out "$work\$n" | Out-Host }
$setup = "$work\a\YosegiSetup.exe"; Check 'packing twice gives the same file' ((Get-FileHash $setup).Hash -eq (Get-FileHash "$work\b\YosegiSetup.exe").Hash)
Check 'its checksum is beside it' ((Get-Content "$setup.sha256") -eq "$((Get-FileHash $setup).Hash.ToLower())  YosegiSetup.exe")

# A new computer, a folder with a space, everything switched on.
$to = "$work\My apps\Yosegi"; Check 'installs' ((Run $setup "/quiet /to `"$to`"") -eq 0); $want = 'Licence of Yosegi.txt', 'Licences.txt', 'Read me.md', 'Remove Yosegi.exe', 'Yosegi.exe', 'helper\networks.py', 'helper\requirements-cpu.txt', 'helper\requirements-cu126.txt', 'helper\requirements.txt', 'helper\separate.py', 'helper\setup.ps1', 'installed.txt'
$have = (Get-ChildItem $to -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($to.Length + 1) } | Sort-Object) -join ', '; Check 'with exactly these files' ($have -eq (($want | Sort-Object) -join ', ')) $have
foreach ($f in 'separate.py', 'networks.py', 'setup.ps1', 'requirements.txt') { Check "$f is the right one" ((Get-FileHash "$to\helper\$f").Hash -eq (Get-FileHash "$root\helper\$f").Hash) }
Check 'the program is the right one' ((Get-FileHash "$to\Yosegi.exe").Hash -eq (Get-FileHash "$Built\Yosegi_artefacts\Release\Yosegi.exe").Hash); Check 'Windows knows it' ((Get-ItemProperty $key -ErrorAction SilentlyContinue).InstallLocation -eq $to); Check 'there are shortcuts' (-not ($links | Where-Object { -not (Test-Path $_) }))
'<FIND file="C:\nowhere.vst3"/>' | Set-Content "$work\q.xml"; $code = Run "$to\Yosegi.exe" "--look-at-plugin `"$work\q.xml`""; Check 'the program runs' ($code -eq 0 -and (Test-Path "$work\q.answer")) $code
$plan = & powershell -NoProfile -ExecutionPolicy Bypass -File "$to\helper\setup.ps1" -Part separation -Plan -Cpu 2>&1; Check 'its setup finds its lists' ($LASTEXITCODE -eq 0 -and "$plan" -match 'requirements-cpu.txt') "$plan"
$good = Tree $to

# A model that does not exist. Whoever has mistyped it gets nothing half done.
$x = "$work\typo"; $code = Run $setup "/quiet /noregistry /noshortcuts /models scnt /to `"$x`""; Check 'a model that does not exist stops it before anything is installed' ($code -eq 1 -and -not (Test-Path $x)) $code

# Over an older one, which had other files.
Set-Content "$to\helper\old.txt" 'from before'; Add-Content "$to\installed.txt" 'helper\old.txt'; Set-Content "$to\helper\mine.txt" 'mine'; Set-Content "$to\helper\separate.py" 'older'; Check 'installs over an older one' ((Run $setup "/quiet /to `"$to`"") -eq 0); Check 'its files are gone, mine are not' (-not (Test-Path "$to\helper\old.txt") -and (Get-Content "$to\helper\mine.txt") -eq 'mine'); Remove-Item "$to\helper\mine.txt"; Check 'the rest is new' ((Tree $to) -eq $good)

# One file cannot be written, so all of the version from before comes back.
Set-Content "$to\helper\separate.py" 'the version before'; $before = Tree $to; $hold = [IO.File]::Open("$to\helper\setup.ps1", 'Open', 'Read', 'Read'); $code = Run $setup "/quiet /to `"$to`""; $hold.Close(); Check 'a file in use stops it' ($code -ne 0) $code; Check 'and nothing has changed' ((Tree $to) -eq $before)
# Broken off between two files. The next try begins with taking that back.
New-Item -ItemType Directory "$to\.before\helper", "$to\.new" -Force | Out-Null; Set-Content "$to\.before\helper\separate.py" 'the version before'; Set-Content "$to\.new\half.bin" 'x'; Set-Content "$to\helper\separate.py" 'half'; Check 'goes on after it was broken off' ((Run $setup "/quiet /to `"$to`"") -eq 0 -and (Tree $to) -eq $good) (Tree $to)
# Yosegi is running.
$hold = [IO.File]::Open("$to\Yosegi.exe", 'Open', 'Read', 'Read'); Check 'not while it is open' ((Run $setup "/quiet /to `"$to`"") -ne 0); Check 'and not removed either' ((Run "$to\Remove Yosegi.exe" "/remove /quiet /to `"$to`"") -ge 0 -and (Test-Path "$to\Yosegi.exe")); Start-Sleep 3; $hold.Close(); Check 'all of it is there' ((Tree $to) -eq $good)

# Damaged on the way: one byte of the archive, a file that is too short, one with more behind it.
$b = [IO.File]::ReadAllBytes($setup); $c = [byte[]]$b.Clone(); $c[$b.Length - 5000] = $c[$b.Length - 5000] -bxor 1; [IO.File]::WriteAllBytes("$work\flipped.exe", $c); [IO.File]::WriteAllBytes("$work\short.exe", $b[0..($b.Length - 1000)]); foreach ($n in 'flipped', 'short') { $x = "$work\x$n"; $code = Run "$work\$n.exe" "/quiet /to `"$x`""; Check "a damaged one is refused: $n" ($code -ne 0 -and -not (Test-Path "$x\Yosegi.exe")) $code }

# Signed, with a certificate that is made here, that nobody trusts, and that is gone with this computer. It shows that the installer still finds its archive.
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Yosegi test, not trusted' -CertStoreLocation Cert:\CurrentUser\My; $env:YOSEGI_SIGN_THUMBPRINT = $cert.Thumbprint; $env:YOSEGI_SIGN_CLOCK = 'none'; New-Item -ItemType Directory "$work\s" | Out-Null; & "$root\scripts\package.ps1" -Built $Built -Out "$work\s" | Out-Host; $env:YOSEGI_SIGN_THUMBPRINT = $null
$x = "$work\signed"; $s = Get-AuthenticodeSignature "$work\s\YosegiSetup.exe"; Check 'the signature belongs to the file' ($s.SignerCertificate.Thumbprint -eq $cert.Thumbprint -and $s.Status -ne 'HashMismatch' -and $s.Status -ne 'NotSigned') $s.Status; Check 'a signed one installs' ((Run "$work\s\YosegiSetup.exe" "/quiet /noregistry /noshortcuts /to `"$x`"") -eq 0 -and (Test-Path "$x\Yosegi.exe")); foreach ($n in 'Yosegi.exe', 'Remove Yosegi.exe') { $s = Get-AuthenticodeSignature "$x\$n"; Check "signed inside too: $n" ($s.SignerCertificate.Thumbprint -eq $cert.Thumbprint -and $s.Status -ne 'HashMismatch') $s.Status }; Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)"

# And away with it. What is not part of it stays.
Set-Content "$to\helper\mine.txt" 'mine'; Start-Process "$to\Remove Yosegi.exe" '/remove /quiet' -Wait; for ($i = 0; $i -lt 60 -and (Test-Path "$to\Yosegi.exe"); $i++) { Start-Sleep -Milliseconds 250 }; Start-Sleep 1
$left = (Get-ChildItem $to -Recurse -File -Force -ErrorAction SilentlyContinue | ForEach-Object Name) -join ', '; Check 'only what is mine is left' ($left -eq 'mine.txt') $left; Check 'Windows has forgotten it' (-not (Test-Path $key) -and -not (Test-Path 'HKCU:\Software\Classes\Yosegi.Project')); Check 'the shortcuts are gone' (-not ($links | Where-Object { Test-Path $_ }))
Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue; if ($bad) { "$bad FAILED"; exit 1 }; 'all passed'; exit 0
