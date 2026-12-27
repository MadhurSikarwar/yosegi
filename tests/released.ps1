# Tries the finished files of a release, and nothing else of the build, on a computer that is thrown away afterwards: checks them, installs, starts and removes.
# Usage: released.ps1 folder-with-the-files [-Signed]
param([Parameter(Mandatory, Position = 0)][string]$Files, [switch]$Signed)
$ErrorActionPreference = 'Stop'; if (-not $env:CI) { throw 'This installs and removes Yosegi for real. It only runs in CI.' }
$root = Split-Path $PSScriptRoot; $script:bad = 0; $work = Join-Path $env:RUNNER_TEMP ('yosegi-released-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); New-Item -ItemType Directory $work | Out-Null
function Check([string]$what, [bool]$ok, $info = '') { if ($ok) { "ok   $what" } else { $script:bad++; "FAIL $what  [$info]" } }
function Run([string]$exe, [string]$with) { $p = Start-Process $exe $with -PassThru -Wait; $p.ExitCode }

foreach ($n in 'YosegiSetup.exe', 'YosegiSetup.exe.sha256', 'YosegiSetup.provenance.json', 'sbom.cdx.json', 'THIRD-PARTY.md') { Check "$n is there" (Test-Path "$Files\$n") }
if ($Signed) { & "$root\scripts\verify.ps1" "$Files\YosegiSetup.exe" | Out-Host } else { & "$root\scripts\verify.ps1" "$Files\YosegiSetup.exe" -Unsigned | Out-Host }; Check 'the check of the release says that all is right' ($LASTEXITCODE -eq 0)
$from = Get-Content "$Files\YosegiSetup.provenance.json" -Raw | ConvertFrom-Json; Check 'it was built from this commit, without changes' ($from.commit -eq "$(& git -C $root rev-parse HEAD)" -and -not $from.changed) $from.commit; Check 'it says whether it is signed' ($from.signed -eq [bool]$Signed)

$to = "$work\A new folder\Yosegi"; $key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Yosegi'; $env:YOSEGI_HOME = "$work\home"; New-Item -ItemType Directory $env:YOSEGI_HOME | Out-Null
Check 'it installs' ((Run "$Files\YosegiSetup.exe" "/quiet /to `"$to`"") -eq 0); foreach ($f in $from.files) { $here = Join-Path $to $f.name.Replace('/', '\'); Check "$($f.name) is the one that was named" ((Test-Path $here) -and (Get-FileHash $here -Algorithm SHA256).Hash -eq $f.sha256) }
$texts = Get-Content "$to\Licences.txt" -Raw -ErrorAction SilentlyContinue; foreach ($n in 'GNU AFFERO GENERAL PUBLIC LICENSE', 'VST3 SDK', 'Xiph', 'LunaSVG', 'SIL OPEN FONT LICENSE') { Check "the licences are there: $n" ($texts -and $texts.Contains($n)) }
Check 'Windows knows which version it is' ((Get-ItemProperty $key -ErrorAction SilentlyContinue).DisplayVersion -eq $from.version) (Get-ItemProperty $key -ErrorAction SilentlyContinue).DisplayVersion

# The program itself, with its window, for some seconds.
$p = Start-Process "$to\Yosegi.exe" -PassThru; Start-Sleep 12; $p.Refresh(); Check 'it starts and goes on running' (-not $p.HasExited) $(if ($p.HasExited) { $p.ExitCode }); if (-not $p.HasExited) { Check 'it has a window' ($p.MainWindowHandle -ne 0) $p.MainWindowTitle; $p.CloseMainWindow() | Out-Null; if (-not $p.WaitForExit(15000)) { Check 'it ends when its window is closed' $false; $p.Kill() } else { Check 'it ends when its window is closed' ($p.ExitCode -eq 0) $p.ExitCode } }

Run "$to\Remove Yosegi.exe" "/remove /quiet /to `"$to`"" | Out-Null; for ($i = 0; $i -lt 40 -and (Test-Path "$to\Yosegi.exe"); $i++) { Start-Sleep -Milliseconds 250 }
Check 'it is removed' (-not (Test-Path "$to\Yosegi.exe") -and -not (Test-Path $key)); Check 'and what is yours stays' (Test-Path $env:YOSEGI_HOME)
if ($bad) { "$bad PROBLEMS"; exit 1 }; 'the release is good'; exit 0
