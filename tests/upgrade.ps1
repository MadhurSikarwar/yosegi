# Installs a real earlier version, uses it, upgrades it, breaks upgrades off at random moments, goes back, and removes it. Then it checks what the release check says about good and bad installers.
# It changes the registry and the desktop, so it only runs where CI is set, on a computer that is thrown away afterwards.
# Usage: upgrade.ps1 old-source old-build new-build
param([Parameter(Mandatory)][string]$OldSource, [Parameter(Mandatory)][string]$OldBuilt, [Parameter(Mandatory)][string]$Built)
$ErrorActionPreference = 'Stop'; if (-not $env:CI) { throw 'This installs and removes Yosegi for real. It only runs in CI.' }
$root = Split-Path $PSScriptRoot; $work = Join-Path $env:RUNNER_TEMP ('yosegi-upgrade-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); New-Item -ItemType Directory "$work\old", "$work\new", "$work\My music" | Out-Null; $script:bad = 0
function Check([string]$what, [bool]$ok, $info = '') { if ($ok) { "ok   $what" } else { $script:bad++; "FAIL $what  [$info]" } }
function Run([string]$exe, [string]$with) { $p = Start-Process $exe $with -PassThru -Wait; $p.ExitCode }
function Tree([string]$d, [string]$but = ' ') { if (Test-Path $d) { (Get-ChildItem $d -Recurse -File -Force | Where-Object FullName -notlike "*$but*" | ForEach-Object { $_.FullName.Substring($d.Length + 1) + ' ' + (Get-FileHash $_.FullName).Hash } | Sort-Object) -join "`n" } }
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Yosegi'

& "$OldSource\scripts\package.ps1" -Built $OldBuilt -Out "$work\old" | Out-Host; & "$root\scripts\package.ps1" -Built $Built -Out "$work\new" | Out-Host; $old = "$work\old\YosegiSetup.exe"; $new = "$work\new\YosegiSetup.exe"
$to = "$work\Yosegi"; Check 'the earlier version installs' ((Run $old "/quiet /to `"$to`"") -eq 0); $was = Tree $to; Check 'they are two versions' ((Get-FileHash $old).Hash -ne (Get-FileHash $new).Hash)

# What somebody has by then: settings, a project, its recording, a folder with a copy of it.
$env:YOSEGI_HOME = "$work\home"; New-Item -ItemType Directory "$work\home\models" | Out-Null; Set-Content "$work\home\prefs.json" '{"countBars": 2, "cacheGB": 7, "somethingNewer": "stays"}'; Set-Content "$work\home\models\weights.part" 'half a model'
& ffmpeg -v error -y -f lavfi -i 'sine=f=330:d=5' -ac 2 -ar 48000 "$work\My music\take.wav"; if ($LASTEXITCODE) { throw 'There is no recording' }
$project = "$work\My music\song.yosegi"; $seed = Get-ChildItem "$root\tests\fuzz\seeds" -File | Where-Object { (Get-Content $_.FullName -Raw) -match '"tracks"' } | Sort-Object Length | Select-Object -Last 1; Copy-Item $seed.FullName $project -Force
$music = Tree "$work\My music"

# Starts what is installed with the project, looks whether it lives, and closes it as a person would.
function Use([string]$which) {
    $p = Start-Process "$to\Yosegi.exe" "`"$project`"" -PassThru; $shown = $false; for ($i = 0; $i -lt 80 -and -not $p.HasExited; $i++) { Start-Sleep -Milliseconds 250; $p.Refresh(); if ($p.MainWindowHandle -ne 0) { $shown = $true; if ($i -gt 40) { break } } }
    Check "$which opens the project" ($shown -and -not $p.HasExited) "$shown $($p.HasExited)"; $null = $p.CloseMainWindow(); if (-not $p.WaitForExit(8000)) { $p.Kill(); $p.WaitForExit() }
    Check "$which leaves the project and the recording as they are" ((Tree "$work\My music") -eq $music); $v = Get-Content "$work\home\prefs.json" -Raw | ConvertFrom-Json; Check "the settings are still there after $which" ($v.countBars -eq 2 -and $v.cacheGB -eq 7) (Get-Content "$work\home\prefs.json" -Raw)
}
Use 'the earlier version'
Check 'the new version installs over it' ((Run $new "/quiet /to `"$to`"") -eq 0); $good = Tree $to; Check 'all files are the new ones' ($good -ne $was -and (Get-FileHash "$to\Yosegi.exe").Hash -eq (Get-FileHash "$Built\Yosegi_artefacts\Release\Yosegi.exe").Hash); Check 'Windows shows one of them' (@(Get-ChildItem (Split-Path $key) | Where-Object PSChildName -like '*Yosegi*').Count -eq 1)
Use 'the new version'; Check 'what a newer version has written stays' ((Get-Content "$work\home\prefs.json" -Raw) -match 'somethingNewer')
Check 'the earlier one can come back' ((Run $old "/quiet /to `"$to`"") -eq 0 -and (Tree $to) -eq $was) (Tree $to)

# Ended by force in the middle of an upgrade, thirty times. Whatever is there afterwards can be started, and the next try puts all of it right.
$oldExe = (Get-FileHash "$to\Yosegi.exe").Hash; $newExe = (Get-FileHash "$Built\Yosegi_artefacts\Release\Yosegi.exe").Hash; $random = [Random]::new(7); $half = 0; $whole = 0; $again = 0; $wrong = @()
for ($i = 0; $i -lt 30; $i++) {
    $p = Start-Process $new "/quiet /noshortcuts /noregistry /to `"$to`"" -PassThru; Start-Sleep -Milliseconds $random.Next(100, 900); if (-not $p.HasExited) { try { $p.Kill() } catch {}; $p.WaitForExit() }
    $h = if (Test-Path "$to\Yosegi.exe") { (Get-FileHash "$to\Yosegi.exe").Hash }; if ($h -ne $oldExe -and $h -ne $newExe) { $wrong += "${i}: the program is $h" }; $t = Tree $to; if ($t -eq $good) { $whole++ } elseif ($t -ne $was) { $half++ }
    # This version has to put it right at once, however soon that is after it was ended.
    if ($i % 2) { $code = Run $new "/quiet /noshortcuts /noregistry /to `"$to`""; if ($code -ne 0 -or (Tree $to) -ne $good) { $wrong += "${i}: this version could not put it right, $code" } }
    # The earlier one looks only once whether somebody still holds a file, such as a virus scanner. That cannot be changed any more, so it may be asked again, as a person would.
    for ($k = 0; $k -lt 4; $k++) { $code = Run $old "/quiet /noshortcuts /noregistry /to `"$to`""; if ($code -eq 0 -and (Tree $to) -eq $was) { break }; $again++; Start-Sleep 1 }
    if ((Tree $to) -ne $was) { $wrong += "${i}: it could not be put right, $code" }
}
Check 'an upgrade that is broken off leaves a program that runs, and the next one works' (-not $wrong) ($wrong -join '; '); "     $half of 30 were broken off halfway, $whole were done already, the earlier version was asked again $again times"
Check 'and the upgrade works after all that' ((Run $new "/quiet /to `"$to`"") -eq 0 -and (Tree $to) -eq $good)

# What the release check says.
function Verify([string]$file, [string[]]$with) { $said = & pwsh -NoProfile -File "$root\scripts\verify.ps1" $file @with 2>&1 | ForEach-Object { "$_" }; $script:said = $said -join '; '; $LASTEXITCODE }
Check 'the release check accepts it, and says that it is not signed' ((Verify $new '-Unsigned') -eq 0 -and $said -match 'is not signed') $said; Check 'without -Unsigned it does not' ((Verify $new @()) -ne 0) $said
New-Item -ItemType Directory "$work\bad" | Out-Null; Copy-Item "$work\new\*" "$work\bad"; $b = [IO.File]::ReadAllBytes($new); $b[$b.Length - 9000] = $b[$b.Length - 9000] -bxor 1; [IO.File]::WriteAllBytes("$work\bad\YosegiSetup.exe", $b); Check 'one changed byte is found' ((Verify "$work\bad\YosegiSetup.exe" '-Unsigned') -ne 0) $said
Set-Content "$work\bad\YosegiSetup.exe.sha256" "$((Get-FileHash "$work\bad\YosegiSetup.exe").Hash.ToLower())  YosegiSetup.exe"; Check 'also when somebody changed the checksum with it' ((Verify "$work\bad\YosegiSetup.exe" '-Unsigned') -ne 0) $said; Copy-Item $old "$work\bad\YosegiSetup.exe" -Force; Check 'and another installer in its place' ((Verify "$work\bad\YosegiSetup.exe" '-Unsigned') -ne 0) $said
$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Yosegi test, not trusted' -CertStoreLocation Cert:\CurrentUser\My; $env:YOSEGI_SIGN_THUMBPRINT = $cert.Thumbprint; $env:YOSEGI_SIGN_CLOCK = 'none'; New-Item -ItemType Directory "$work\self" | Out-Null; & "$root\scripts\package.ps1" -Built $Built -Out "$work\self" | Out-Host; $env:YOSEGI_SIGN_THUMBPRINT = $null
Check 'a certificate that somebody made for themselves is not taken for a signature' ((Verify "$work\self\YosegiSetup.exe" @()) -ne 0 -and $said -match 'no good') $said; Check 'nor with -Unsigned' ((Verify "$work\self\YosegiSetup.exe" '-Unsigned') -ne 0) $said; Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)"

# Away with it. What belongs to somebody stays.
$mine = Tree "$work\home"; Start-Process "$to\Remove Yosegi.exe" '/remove /quiet' -Wait; for ($i = 0; $i -lt 60 -and (Test-Path "$to\Yosegi.exe"); $i++) { Start-Sleep -Milliseconds 250 }; Start-Sleep 2
Check 'it is gone' (-not (Test-Path $to)) (Tree $to); Check 'projects, recordings and settings are not' ((Tree "$work\My music") -eq $music -and (Tree "$work\home") -eq $mine); Check 'nor is anything left of the cage' (-not (Test-Path "$env:LOCALAPPDATA\Packages\Yosegi.Media")) (Get-ChildItem "$env:LOCALAPPDATA\Packages" -Filter 'yosegi*' -ErrorAction SilentlyContinue | ForEach-Object Name)
Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue; if ($bad) { "$bad FAILED"; exit 1 }; 'all passed'; exit 0
