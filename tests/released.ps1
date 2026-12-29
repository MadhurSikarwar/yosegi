# Tries the finished files of a release, and nothing else of the build, on a computer that is thrown away afterwards: checks them, installs, starts and removes.
# Usage: released.ps1 folder-with-the-files [-Signed]
param([Parameter(Mandatory, Position = 0)][string]$Files, [switch]$Signed)
$ErrorActionPreference = 'Stop'; if (-not $env:CI) { throw 'This installs and removes Yosegi for real. It only runs in CI.' }
$root = Split-Path $PSScriptRoot; $script:bad = 0; $work = Join-Path $env:RUNNER_TEMP ('yosegi-released-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); New-Item -ItemType Directory $work | Out-Null
function Check([string]$what, [bool]$ok, $info = '') { if ($ok) { "ok   $what" } else { $script:bad++; "FAIL $what  [$info]" } }
function Run([string]$exe, [string]$with) { $p = Start-Process $exe $with -PassThru -Wait; $p.ExitCode }

foreach ($n in 'YosegiSetup.exe', 'YosegiSetup.exe.sha256', 'YosegiSetup.provenance.json', 'sbom.cdx.json', 'THIRD-PARTY.md', 'LICENCES.txt', 'LICENSE') { Check "$n is there" (Test-Path "$Files\$n") }
if ($Signed) { & "$root\scripts\verify.ps1" "$Files\YosegiSetup.exe" | Out-Host } else { & "$root\scripts\verify.ps1" "$Files\YosegiSetup.exe" -Unsigned | Out-Host }; Check 'the check of the release says that all is right' ($LASTEXITCODE -eq 0)
$from = Get-Content "$Files\YosegiSetup.provenance.json" -Raw | ConvertFrom-Json; Check 'it was built from this commit, without changes' ($from.commit -eq "$(& git -C $root rev-parse HEAD)" -and -not $from.changed) $from.commit; Check 'it says whether it is signed' ($from.signed -eq [bool]$Signed)

$to = "$work\A new folder\Yosegi"; $key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Yosegi'; $env:YOSEGI_HOME = "$work\home"; New-Item -ItemType Directory $env:YOSEGI_HOME | Out-Null
Check 'it installs' ((Run "$Files\YosegiSetup.exe" "/quiet /to `"$to`"") -eq 0); foreach ($f in $from.files) { $here = Join-Path $to $f.name.Replace('/', '\'); Check "$($f.name) is the one that was named" ((Test-Path $here) -and (Get-FileHash $here -Algorithm SHA256).Hash -eq $f.sha256) }
Check 'its own licence is there, word for word' ((Get-FileHash "$to\Licence of Yosegi.txt" -ErrorAction SilentlyContinue).Hash -eq (Get-FileHash "$root\LICENSE").Hash); $info = (Get-Item "$to\Yosegi.exe").VersionInfo; Check 'the program says whose it is' ($info.LegalCopyright -match 'Madhur Sikarwar.*AGPL-3.0-only' -and $info.ProductName -eq 'Yosegi' -and $info.ProductVersion -like "$($from.version)*") "$($info.LegalCopyright), $($info.ProductName) $($info.ProductVersion)"
$texts = Get-Content "$to\Licences.txt" -Raw -ErrorAction SilentlyContinue; foreach ($n in 'GNU AFFERO GENERAL PUBLIC LICENSE', 'VST3 SDK', 'Xiph', 'LunaSVG', 'SIL OPEN FONT LICENSE') { Check "the licences are there: $n" ($texts -and $texts.Contains($n)) }
Check 'Windows knows which version it is' ((Get-ItemProperty $key -ErrorAction SilentlyContinue).DisplayVersion -eq $from.version) (Get-ItemProperty $key -ErrorAction SilentlyContinue).DisplayVersion

# Nothing of the computer that built it: no folder of a user or of the build in any file, and nothing that is only for finding mistakes. The bare names of two files are allowed, by which a crash finds the one that explains it. Those files themselves are not in here.
foreach ($f in Get-ChildItem $to -Recurse -File) { $all = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($f.FullName)); $found = [regex]::Matches("$all`n$($all.Replace("`0", ''))", '(?i)[a-z]:\\(users|a|actions-runner)\\[ -~]{0,60}|[ -~]{0,60}\.pdb') | Where-Object { $_.Value -cnotin 'Yosegi.pdb', 'YosegiSetup.pdb' } | Select-Object -First 3; Check "$($f.Name) names no folder of another computer" (-not $found) "$found" }

# The first start of somebody who has nothing: no settings, no FFmpeg, no plugins, and on these computers no sound card either. The window is read in the way that Windows offers to people who cannot see it.
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes; $A = [Windows.Automation.AutomationElement]; $path = $env:PATH; $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
function Start-And-Read([string]$what) {
    $p = Start-Process "$to\Yosegi.exe" -PassThru; $seen = @{}; for ($i = 0; $i -lt 30 -and -not $p.HasExited; $i++) { Start-Sleep -Milliseconds 500; $p.Refresh(); if ($p.MainWindowHandle -ne 0) { try { $w = $A::FromHandle($p.MainWindowHandle); foreach ($n in 'Set up extras', 'Install', 'Import', 'Export') { if (-not $seen[$n] -and $w.FindFirst('Descendants', [Windows.Automation.PropertyCondition]::new($A::NameProperty, $n))) { $seen[$n] = $true } } } catch { } } }
    Check "$what, it starts and goes on running" (-not $p.HasExited) $(if ($p.HasExited) { $p.ExitCode }) | Out-Host; if (-not $p.HasExited) { Check 'it has a window' ($p.MainWindowHandle -ne 0) $p.MainWindowTitle | Out-Host; $p.CloseMainWindow() | Out-Null; if (-not $p.WaitForExit(15000)) { Check 'it ends when its window is closed' $false | Out-Host; $p.Kill() } else { Check 'it ends when its window is closed' ($p.ExitCode -eq 0) $p.ExitCode | Out-Host } }
    $seen
}
$first = Start-And-Read 'without FFmpeg'; Check 'it offers to set up what is missing' ($first['Set up extras'] -and $first['Install']) "$($first.Keys)"; Check 'and has all of its window' ($first['Import'] -and $first['Export']) "$($first.Keys)"
# What its button runs. After that nothing is offered any more.
& "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "$to\helper\setup.ps1" -Part ffmpeg | Out-Host; Check 'FFmpeg can be installed from there' ($LASTEXITCODE -eq 0 -and (Test-Path "$env:YOSEGI_HOME\ffmpeg\ffmpeg.exe") -and (Test-Path "$env:YOSEGI_HOME\ffmpeg\ffprobe.exe")) $LASTEXITCODE
$second = Start-And-Read 'with FFmpeg'; Check 'it does not ask again' (-not $second['Set up extras'] -and $second['Import']) "$($second.Keys)"; $env:PATH = $path

function Remove-It { Run "$to\Remove Yosegi.exe" "/remove /quiet /to `"$to`"" | Out-Null; for ($i = 0; $i -lt 40 -and (Test-Path "$to\Yosegi.exe"); $i++) { Start-Sleep -Milliseconds 250 } }
Remove-It; Check 'it is removed' (-not (Test-Path "$to\Yosegi.exe") -and -not (Test-Path $key)); Check 'and what is yours stays' (Test-Path $env:YOSEGI_HOME)

# On a computer that does not reach GitHub at all. The names of this one are put back afterwards.
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"; $env:YOSEGI_HOME = "$work\home without a connection"; $names = "$env:SystemRoot\System32\drivers\etc\hosts"; $before = [IO.File]::ReadAllBytes($names)
try { Add-Content $names "`r`n0.0.0.0 github.com"; ipconfig /flushdns | Out-Null; $code = Run "$Files\YosegiSetup.exe" "/quiet /ffmpeg /to `"$to`"" } finally { [IO.File]::WriteAllBytes($names, $before); ipconfig /flushdns | Out-Null }
Check 'without a connection, it says that FFmpeg is missing' ($code -eq 3) $code; Check 'and Yosegi is installed all the same' ((Test-Path "$to\Yosegi.exe") -and -not (Test-Path "$env:YOSEGI_HOME\ffmpeg"))
# Where curl finds no way out, as behind the proxy of a company, the one that Windows knows is taken. Nothing answers at that address, and only curl looks there.
$env:HTTPS_PROXY = 'http://127.0.0.1:9'; $code = Run "$Files\YosegiSetup.exe" "/quiet /ffmpeg /to `"$to`""; Remove-Item Env:HTTPS_PROXY; Check 'where curl does not get through, FFmpeg comes all the same' ($code -eq 0 -and (Test-Path "$env:YOSEGI_HOME\ffmpeg\ffmpeg.exe")) $code; Remove-It

# The way of nearly everybody: the window of the installer, its buttons, and then Yosegi, on a computer that has nothing. The download is broken off once.
$env:YOSEGI_HOME = "$work\a new home"
function Get-Names($p) { $p.Refresh(); if ($p.HasExited -or $p.MainWindowHandle -eq 0) { return @() }; try { @($A::FromHandle($p.MainWindowHandle).FindAll('Subtree', [Windows.Automation.Condition]::TrueCondition) | ForEach-Object { $_.Current.Name } | Where-Object { $_ }) } catch { @() } }
function Wait-Names($p, [scriptblock]$right, [int]$seconds) { $n = @(); for ($t = [Diagnostics.Stopwatch]::StartNew(); $t.Elapsed.TotalSeconds -lt $seconds -and -not $p.HasExited;) { $n = Get-Names $p; if (& $right $n) { return $true }; Start-Sleep -Milliseconds 200 }; "     the window says: $($n -join ' | ')" | Out-Host; $false }
function Press($p, [string]$name) { try { $b = $A::FromHandle($p.MainWindowHandle).FindFirst('Descendants', [Windows.Automation.PropertyCondition]::new($A::NameProperty, $name)); $b.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke(); $true } catch { "     $name cannot be pressed: $($_.Exception.Message)" | Out-Host; $false } }
$p = Start-Process "$Files\YosegiSetup.exe" "/to `"$to`"" -PassThru; Check 'the installer has a window' (Wait-Names $p { 'Install' -in $args[0] -and 'Cancel' -in $args[0] } 60)
# Separating songs is wanted here as well. It is off until somebody ticks it.
$box = $A::FromHandle($p.MainWindowHandle).FindAll('Descendants', [Windows.Automation.Condition]::TrueCondition) | Where-Object { $_.Current.Name -like 'Also set up separating songs*' } | Select-Object -First 1; $tick = if ($box) { $box.GetCurrentPattern([Windows.Automation.TogglePattern]::Pattern) }
Check 'separating songs is offered, and off' ($tick -and $tick.Current.ToggleState -eq 'Off'); if ($tick) { $tick.Toggle(); Start-Sleep -Milliseconds 500; Check 'and can be ticked' ($tick.Current.ToggleState -eq 'On') }
Check 'its button can be pressed' (Press $p 'Install'); Check 'it installs, and then fetches FFmpeg by itself' ((Wait-Names $p { 'Skip' -in $args[0] } 120) -and (Test-Path "$to\Yosegi.exe")); Check 'that can be skipped' ((Press $p 'Skip') -and (Wait-Names $p { 'Try again' -in $args[0] -and 'Open Yosegi' -in $args[0] } 60))
Check 'and taken up again' ((Press $p 'Try again') -and (Wait-Names $p { 'Skip' -in $args[0] } 30)); Check 'until everything is ready' (Wait-Names $p { 'Open Yosegi' -in $args[0] -and 'Close' -in $args[0] -and 'Try again' -notin $args[0] } 1500); Check 'FFmpeg is there' ((Test-Path "$env:YOSEGI_HOME\ffmpeg\ffmpeg.exe") -and (Test-Path "$env:YOSEGI_HOME\ffmpeg\ffprobe.exe") -and -not (Test-Path "$env:YOSEGI_HOME\*.zip")) "$(Get-ChildItem $env:YOSEGI_HOME -ErrorAction SilentlyContinue | ForEach-Object Name)"
& "$PSScriptRoot\separation.ps1" $env:YOSEGI_HOME "$to\helper" | Out-Host; Check 'separating songs works' ($LASTEXITCODE -eq 0)
Check 'it opens Yosegi and ends' ((Press $p 'Open Yosegi') -and $p.WaitForExit(20000)); $y = $null; for ($i = 0; $i -lt 60 -and -not $y; $i++) { Start-Sleep -Milliseconds 500; $y = Get-Process Yosegi -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$to\Yosegi.exe" -and $_.MainWindowHandle -ne 0 } | Select-Object -First 1 }
Check 'Yosegi is open' ([bool]$y); if ($y) { Check 'with all of its window' (Wait-Names $y { 'Import' -in $args[0] -and 'Export' -in $args[0] } 30); Start-Sleep 12; $n = Get-Names $y; Check 'and there is nothing left to set up' ('Import' -in $n -and 'Set up extras' -notin $n) "$n"; $y.CloseMainWindow() | Out-Null; if (-not $y.WaitForExit(15000)) { Check 'it ends when its window is closed' $false; $y.Kill() } }
$env:PATH = $path; Remove-It; Check 'and it can be removed again' (-not (Test-Path "$to\Yosegi.exe") -and -not (Test-Path $key))
if ($bad) { "$bad PROBLEMS"; exit 1 }; 'the release is good'; exit 0
