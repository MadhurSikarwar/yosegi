# Copies the built app to your user folder and adds shortcuts, for people who build Yosegi themselves. Run it yourself, not from inside another app.
# Usage: powershell -ExecutionPolicy Bypass -File scripts\install.ps1 [-Remove] [-To folder] [-NoShortcuts]
param([string]$To = (Join-Path $env:USERPROFILE 'Apps\Yosegi'), [switch]$Remove, [switch]$NoShortcuts)
$ErrorActionPreference = 'Stop'
$links = @((Join-Path ([Environment]::GetFolderPath('Desktop')) 'Yosegi.lnk'), (Join-Path ([Environment]::GetFolderPath('Programs')) 'Yosegi.lnk'))
if (Get-Process Yosegi -ErrorAction SilentlyContinue | Where-Object Path -eq (Join-Path $To 'Yosegi.exe')) { throw 'Close Yosegi first.' }

if ($Remove) {
    foreach ($l in $links) { if (Test-Path $l) { Remove-Item $l } }
    # Only what was put there. Anything else in the folder belongs to somebody.
    foreach ($f in 'Yosegi.exe', 'helper\separate.py', 'helper\networks.py', 'helper\setup.ps1') { Remove-Item (Join-Path $To $f) -ErrorAction SilentlyContinue }
    Remove-Item (Join-Path $To 'helper\requirements*.txt') -ErrorAction SilentlyContinue
    foreach ($d in (Join-Path $To 'helper'), $To) { if ((Test-Path $d) -and -not (Get-ChildItem $d -Force)) { Remove-Item $d } }
    'Yosegi was removed. Your projects, and settings in .yosegi, are still there.'; exit 0
}

$built = Join-Path $env:USERPROFILE 'build\yosegi\Yosegi_artefacts\Release'
if (-not (Test-Path (Join-Path $built 'Yosegi.exe'))) { throw 'Build Yosegi first: scripts\build.cmd Yosegi' }
New-Item -ItemType Directory -Force (Join-Path $To 'helper') | Out-Null
# The lists of packages belong to the script that sets the separation up. The program comes last and in one step, so an interrupted copy leaves the one from before.
Copy-Item (Join-Path $built 'helper\separate.py'), (Join-Path $built 'helper\networks.py'), (Join-Path $built 'helper\setup.ps1'), (Join-Path $built 'helper\requirements*.txt') (Join-Path $To 'helper') -Force
Copy-Item (Join-Path $built 'Yosegi.exe') (Join-Path $To 'Yosegi.new') -Force; Move-Item (Join-Path $To 'Yosegi.new') (Join-Path $To 'Yosegi.exe') -Force
if (-not $NoShortcuts) {
    $shell = New-Object -ComObject WScript.Shell
    foreach ($l in $links) { $s = $shell.CreateShortcut($l); $s.TargetPath = Join-Path $To 'Yosegi.exe'; $s.WorkingDirectory = $To; $s.Description = 'Yosegi audio mixer'; $s.Save() }
}
"Yosegi is in $To"
