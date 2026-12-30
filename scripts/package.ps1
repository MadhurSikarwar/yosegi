# Builds YosegiSetup.exe, one file that installs Yosegi on any Windows 10 or 11 computer.
# Usage: powershell -ExecutionPolicy Bypass -File scripts\package.ps1 [-Built folder] [-Out folder]
#   -Built takes programs that are built already. The same programs always give the same file.
# With a certificate, all programs in it are signed, and so is the file itself. docs/RELEASE.md says how.
param([string]$Built, [string]$Out)
$ErrorActionPreference = 'Stop'; $root = Split-Path $PSScriptRoot
if (-not $Built) { & "$PSScriptRoot\build.cmd" Yosegi YosegiSetup; if ($LASTEXITCODE -ne 0) { throw 'The build failed' }; $Built = Join-Path $env:USERPROFILE 'build\yosegi' }
if (-not $Out) { $Out = $Built }
$stub = Join-Path $Built 'YosegiSetup_artefacts\Release\YosegiSetup.exe'; $target = Join-Path $Out 'YosegiSetup.exe'; $made = "$target.part"
$stage = Join-Path ([IO.Path]::GetTempPath()) ('yosegi-package-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); $zip = "$stage.zip"
try {
    New-Item -ItemType Directory (Join-Path $stage 'helper') -Force | Out-Null
    Copy-Item (Join-Path $Built 'Yosegi_artefacts\Release\Yosegi.exe') $stage; Copy-Item $stub (Join-Path $stage 'Remove Yosegi.exe'); Copy-Item "$root\LICENSE" (Join-Path $stage 'Licence of Yosegi.txt'); Copy-Item "$root\docs\LICENCES.txt" (Join-Path $stage 'Licences.txt') # all of them ask for that
    [IO.File]::WriteAllText((Join-Path $stage 'Read me.md'), ([IO.File]::ReadAllText("$root\README.md") -replace '(?s)<!-- downloads:begin .*?<!-- downloads:end -->\r?\n', '')) # without the buttons, because whoever reads it there has downloaded it already
    Copy-Item "$root\helper\separate.py", "$root\helper\networks.py", "$root\helper\setup.ps1", "$root\helper\requirements.txt", "$root\helper\requirements-cpu.txt", "$root\helper\requirements-cu126.txt" (Join-Path $stage 'helper')
    & "$PSScriptRoot\sign.ps1" (Join-Path $stage 'Yosegi.exe'), (Join-Path $stage 'Remove Yosegi.exe'); if ($LASTEXITCODE) { throw 'Signing failed' }

    # Always in the same order and with the same date, so that two people who build the same get the same.
    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $a = [IO.Compression.ZipFile]::Open($zip, 'Create')
    try { foreach ($f in Get-ChildItem $stage -Recurse -File | Sort-Object { $_.FullName.ToLowerInvariant() }) { $e = $a.CreateEntry($f.FullName.Substring($stage.Length + 1).Replace('\', '/'), 'Optimal'); $e.LastWriteTime = [DateTimeOffset]::new(2020, 1, 1, 0, 0, 0, [TimeSpan]::Zero); $w = $e.Open(); try { $b = [IO.File]::ReadAllBytes($f.FullName); $w.Write($b, 0, $b.Length) } finally { $w.Dispose() } } }
    finally { $a.Dispose() }

    # The program finds the archive at its own end: the archive, its SHA-256, its length, and a mark. A signature comes after that and begins at a multiple of eight.
    $data = [IO.File]::ReadAllBytes($zip); $s = [IO.File]::ReadAllBytes($stub); $sha = [Security.Cryptography.SHA256]::Create().ComputeHash($data); $gap = (8 - ($s.Length + $data.Length) % 8) % 8
    $f = [IO.File]::Create($made); try { foreach ($part in $s, [byte[]]::new($gap), $data, $sha, [BitConverter]::GetBytes([int64]$data.Length), [Text.Encoding]::ASCII.GetBytes('YOSEGI02')) { $f.Write($part, 0, $part.Length) } } finally { $f.Close() }
    & "$PSScriptRoot\sign.ps1" $made; if ($LASTEXITCODE) { throw 'Signing failed' }
    # Where it comes from and what is in it, for whoever wants to compare. scripts\verify.ps1 does.
    $log = Get-Content (Join-Path $Built 'CMakeCache.txt') -ErrorAction SilentlyContinue; $cl = ($log | Select-String '^CMAKE_CXX_COMPILER:[A-Z]+=(.*)$' | Select-Object -First 1).Matches.Groups[1].Value; $commit = (& git -C $root rev-parse HEAD 2>$null); $changed = [bool](& git -C $root status --porcelain --untracked-files=no 2>$null); $source = Get-Content "$root\CMakeLists.txt" -Raw
    $files = foreach ($f in Get-ChildItem $stage -Recurse -File | Sort-Object { $_.FullName.ToLowerInvariant() }) { [ordered]@{ name = $f.FullName.Substring($stage.Length + 1).Replace('\', '/'); size = $f.Length; sha256 = (Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower() } }
    $about = [ordered]@{ about = 'Where this installer comes from. It is as trustworthy as the place where you found it, because it is not signed itself.'; version = [regex]::Match($source, 'project\(Yosegi VERSION ([\d.]+)').Groups[1].Value; commit = "$commit"; changed = $changed; source = 'https://github.com/MadhurSikarwar/yosegi'; juce = [regex]::Match($source, 'GIT_TAG ([0-9a-f]{40})').Groups[1].Value; compiler = $(if ($cl -match 'MSVC/([\d.]+)') { "MSVC $($Matches[1])" } else { Split-Path "$cl" -Leaf }); run = $(if ($env:GITHUB_RUN_ID) { "https://github.com/$env:GITHUB_REPOSITORY/actions/runs/$env:GITHUB_RUN_ID" } else { 'built by hand' }); signed = [bool]($env:YOSEGI_SIGN_THUMBPRINT -or $env:YOSEGI_SIGN_DLIB); setup = [ordered]@{ name = 'YosegiSetup.exe'; size = (Get-Item $made).Length; sha256 = (Get-FileHash $made -Algorithm SHA256).Hash.ToLower() }; files = @($files) }
    [IO.File]::WriteAllText((Join-Path $Out 'YosegiSetup.provenance.json'), (($about | ConvertTo-Json -Depth 5) -replace "`r`n", "`n") + "`n"); Move-Item $made $target -Force
}
finally { foreach ($p in $stage, $zip, $made) { if (Test-Path $p) { Remove-Item $p -Recurse -Force } } }
"$((Get-FileHash $target -Algorithm SHA256).Hash.ToLower())  YosegiSetup.exe" | Out-File "$target.sha256" -Encoding ascii # to be published next to the file
"$target, $([math]::Round((Get-Item $target).Length / 1MB, 1)) MB, $(if ((Get-AuthenticodeSignature $target).SignerCertificate) { 'signed' } else { 'not signed' })"
