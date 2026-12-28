# Installs what Yosegi uses besides itself. The app runs this when you ask it to; you can also run it by hand.
# Safe to run again: it only adds what is missing. -Plan only says what it would do.
# Usage: powershell -ExecutionPolicy Bypass -File setup.ps1 [-Part all|ffmpeg|separation] [-Cpu] [-Plan] [-Update] [-Own]
#   -Cpu does without the graphics card, and -Update puts the versions that Yosegi is tested with in the place of older ones that work.
#   -Own wants the FFmpeg that Yosegi is tested with, whatever else there is on the computer. The installer asks for that, so that it is the same everywhere.
param([ValidateSet('all', 'ffmpeg', 'separation')][string]$Part = 'all', [switch]$Cpu, [switch]$Plan, [switch]$Update, [switch]$Own)
# Whoever starts the installer from PowerShell 7 hands its modules down to this older one, which cannot load them and then has no Join-Path. Its own are all that is needed.
$env:PSModulePath = "$PSHOME\Modules"
$ErrorActionPreference = 'Continue'

function Test-Tool($name) { [bool](Get-Command $name -ErrorAction SilentlyContinue) }
function Get-Quoted([string[]]$with) { ($with | ForEach-Object { if ($_ -eq '' -or $_ -match '[\s"]') { '"' + ($_ -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"' } else { $_ } }) -join ' ' }
# Runs a program, passes on what it says, and says something itself when it is silent for long. Whoever waits for this script gives it up after ten minutes without a word, and a slow connection takes longer than that for a large file.
function Invoke-Step([string]$what, [string]$exe, [string[]]$with, [int]$every = 20) {
    "$what..."
    if ($Plan) { "  would run: $exe $($with -join ' ')"; return }
    $said = [IO.Path]::GetTempFileName(); $wrong = [IO.Path]::GetTempFileName(); $streams = @()
    try {
        $p = Start-Process $exe (Get-Quoted $with) -NoNewWindow -PassThru -RedirectStandardOutput $said -RedirectStandardError $wrong -ErrorAction Stop; $null = $p.Handle # without that there is no exit code later
        $streams = $said, $wrong | ForEach-Object { [IO.StreamReader]::new([IO.File]::Open($_, 'Open', 'Read', 'ReadWrite')) }; $rest = '', ''; $begun = Get-Date; $last = $begun
        while ($true) {
            $over = $p.HasExited
            for ($k = 0; $k -lt 2; $k++) { $lines = ($rest[$k] + $streams[$k].ReadToEnd()) -split "\r?\n|\r"; $rest[$k] = if ($over) { '' } else { $lines[-1] }; foreach ($l in $(if ($over) { $lines } elseif ($lines.Count -gt 1) { $lines[0..($lines.Count - 2)] })) { $l = "$l".Trim(); if ($l.Length -gt 3 -and $l -match '[A-Za-z]{3}') { $l; $last = Get-Date } } }
            if ($over) { break }
            if (((Get-Date) - $last).TotalSeconds -ge $every) { $m = [int][math]::Floor(((Get-Date) - $begun).TotalMinutes); "$what, $(if ($m -lt 1) { 'less than a minute' } elseif ($m -eq 1) { '1 minute' } else { "$m minutes" }) so far..."; $last = Get-Date }
            Start-Sleep -Milliseconds 300
        }
        $p.WaitForExit(); $code = $p.ExitCode
    } catch { "$($_.Exception.Message)"; $code = 1 } finally { $streams | ForEach-Object { $_.Dispose() }; Remove-Item $said, $wrong -ErrorAction SilentlyContinue }
    if ($code -ne 0) { "Failed: $what"; exit 1 }
}
# Fetches one file and says how far it is. A connection that breaks off goes on from where it was, also the next time somebody tries.
# curl is part of Windows, but it does not know the proxy that is set there, and some companies do not let it run. When it brings nothing twice in a row, .NET takes over, which does know it. When that brings nothing twice either, it is given up.
function Get-File([string]$what, [string]$url, [string]$to, [long]$bytes, [string]$proto = '=https', [int]$pause = 3, [string]$curl = "$env:SystemRoot\System32\curl.exe") {
    $size = { if (Test-Path $to) { (Get-Item $to).Length } else { 0 } }; $script:shown = 0; $nothing = 0; $net = $false
    $tell = { param($now) $n = [int][math]::Floor($now / 1e6); if ($n -ne $script:shown) { $script:shown = $n; "Downloading $what, $n of $([int][math]::Floor($bytes / 1e6)) MB" } }
    while ($true) {
        $have = & $size; if ($have -gt $bytes) { Remove-Item $to; $have = 0 }; if ($have -eq $bytes) { return }; $p = $null
        if (-not $net) { $p = Start-Process $curl (Get-Quoted @('-sSfL', '--proto', $proto, '--connect-timeout', '20', '--speed-limit', '1000', '--speed-time', '60', '-C', "$have", '-o', $to, $url)) -NoNewWindow -PassThru -ErrorAction SilentlyContinue; if (-not $p) { $net = $true } }
        if ($p) { $null = $p.Handle; while (-not $p.HasExited) { Start-Sleep -Milliseconds 400; & $tell (& $size) } } else { Copy-Rest $url $to $have ($proto -eq '=https') $tell }
        $now = & $size; if ($now -eq $bytes) { return }; if ($now -gt $have) { $nothing = 0 } else { $nothing++ }; if ($nothing -ge 2) { if ($net) { return }; $net = $true; $nothing = 0 }
        if ($now -gt 0) { 'The connection was lost. Going on from there...' } else { 'There is no connection. Trying again...' }; Start-Sleep $pause
    }
}
# What is missing of a file, with .NET. It comes back when all is there or the connection ends, and whoever calls it looks at what it has brought.
function Copy-Rest([string]$url, [string]$to, [long]$have, [bool]$safe, [scriptblock]$tell) {
    $r = $null; $out = $null
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $q = [Net.WebRequest]::Create($url); $q.UserAgent = 'curl'; $q.Timeout = 20000; $q.ReadWriteTimeout = 60000; if ($q.Proxy) { $q.Proxy.Credentials = [Net.CredentialCache]::DefaultCredentials }; if ($have) { $q.AddRange($have) }
        $r = $q.GetResponse(); if ($safe -and $r.ResponseUri.Scheme -ne 'https') { return }
        $in = $r.GetResponseStream(); $from = [int]$r.StatusCode -eq 206; if (-not $from) { $have = 0 }; $out = [IO.File]::Open($to, $(if ($from) { 'Append' } else { 'Create' }), 'Write', 'Read'); $b = New-Object byte[] 262144 # one that cannot go on from there sends everything again
        while (($n = $in.Read($b, 0, $b.Length)) -gt 0) { $out.Write($b, 0, $n); $have += $n; & $tell $have }
    } catch { } finally { if ($out) { $out.Dispose() }; if ($r) { $r.Close() } }
}
# Two at once, say the installer and Yosegi, would write into the same file. The second one waits here until the first one is done. Returns whether it had to. The turn is over when this script ends, however that happens.
function Wait-Turn([string]$name, [string]$what, [int]$every = 20000) {
    $script:turn = New-Object Threading.Mutex($false, $name); $waited = $false; $wait = 0
    while ($true) { try { if ($script:turn.WaitOne($wait)) { return $waited } } catch [Threading.AbandonedMutexException] { return $waited }; Write-Host $what; $waited = $true; $wait = $every }
}
function Install-Package([string]$what, [string]$id) {
    if (-not (Test-Tool winget)) { if ($Plan) { "$what is missing. winget would install it, but that is missing too."; return }; "$what is missing, and so is winget, which would install it. Update 'App Installer' in the Microsoft Store, then try again."; exit 1 }
    Invoke-Step "Installing $what" 'winget' @('install', '--id', $id, '--exact', '--silent', '--scope', 'user', '--accept-package-agreements', '--accept-source-agreements', '--disable-interactivity')
}

$data = if ($env:YOSEGI_HOME) { $env:YOSEGI_HOME } else { Join-Path $env:USERPROFILE '.yosegi' }

# FFmpeg is taken as it is if there is one that can do all that Yosegi asks of it. Otherwise the version that Yosegi is tested with is downloaded, and used only if it is that file to the last bit.
$version = '9.1'; $sha = 'f9a83be8f97b8989a223a15e4af234accd0842bacf7c126af5a3aae759785e48'; $bytes = 264268459
function Test-FFmpeg([string]$exe) { if (-not (Test-Path $exe) -or -not (Test-Path (Join-Path (Split-Path $exe) 'ffprobe.exe'))) { return $false }; $said = (& $exe -hide_banner -version 2>$null) -join ' '; [bool]($LASTEXITCODE -eq 0 -and -not ('soxr', 'mp3lame', 'opus' | Where-Object { $said -notmatch "--enable-lib$_" })) }
function Install-FFmpeg {
    $to = Join-Path $data 'ffmpeg'; $new = "$to.new"; $zip = Join-Path $data "ffmpeg-$version.zip"; $url = "https://github.com/GyanD/codexffmpeg/releases/download/$version/ffmpeg-$version-full_build.zip"
    "Downloading FFmpeg $version, $([int]($bytes / 1e6)) MB..."; if ($Plan) { "  would download: $url"; return }
    $drive = Get-PSDrive -Name (Split-Path $data -Qualifier).TrimEnd(':') -ErrorAction SilentlyContinue; if ($drive -and $drive.Free -lt 1GB) { "There is not enough room on drive $($drive.Name). FFmpeg needs about 1 GB while it is installed."; exit 1 }
    New-Item -ItemType Directory -Force $data | Out-Null; $right = { (Test-Path $zip) -and (Get-FileHash $zip -Algorithm SHA256).Hash -eq $sha }
    if (-not (& $right)) {
        Get-File 'FFmpeg' $url $zip $bytes; if ((Test-Path $zip) -and (Get-Item $zip).Length -eq $bytes -and -not (& $right)) { Remove-Item $zip; Get-File 'FFmpeg' $url $zip $bytes } # whole, but another file: once more from the beginning
        if (-not (& $right)) { if ((Test-Path $zip) -and (Get-Item $zip).Length -eq $bytes) { Remove-Item $zip; 'What was downloaded is not the FFmpeg that was expected, so it was thrown away.' } else { 'FFmpeg could not be downloaded. Check the connection to the internet, then try again. What is there already is kept.' }; exit 1 }
    }
    'Unpacking FFmpeg...'; if (Test-Path $new) { Remove-Item $new -Recurse -Force }; New-Item -ItemType Directory $new | Out-Null; Add-Type -AssemblyName System.IO.Compression.FileSystem; $a = [IO.Compression.ZipFile]::OpenRead($zip)
    try { foreach ($n in 'bin/ffmpeg.exe', 'bin/ffprobe.exe', 'LICENSE') { $e = $a.GetEntry("ffmpeg-$version-full_build/$n"); if ($e) { [IO.Compression.ZipFileExtensions]::ExtractToFile($e, (Join-Path $new (Split-Path $n -Leaf))) } } } finally { $a.Dispose() }
    if (-not (Test-FFmpeg (Join-Path $new 'ffmpeg.exe'))) { 'FFmpeg does not run on this computer'; exit 1 }
    if (Test-Path $to) { Remove-Item $to -Recurse -Force -ErrorAction SilentlyContinue }; try { Rename-Item $new $to -ErrorAction Stop } catch { "FFmpeg could not be put in its place: $($_.Exception.Message)"; exit 1 }; Remove-Item $zip -ErrorAction SilentlyContinue; 'FFmpeg is ready'
}
if ($Part -ne 'separation') {
    $found = @((Join-Path $data 'ffmpeg\ffmpeg.exe')) + @(Get-Command ffmpeg.exe -CommandType Application -All -ErrorAction SilentlyContinue | ForEach-Object Source) + @(Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Links\ffmpeg.exe')
    if ($Own) { $found = @($found[0]) }; $ready = { [bool]($found | Where-Object { (Test-FFmpeg $_) -and (-not $Own -or "$(& $_ -hide_banner -version 2>$null | Select-Object -First 1)" -match "^ffmpeg version $([regex]::Escape($version))[- ]") } | Select-Object -First 1) }
    if (-not $Update -and (& $ready)) { 'FFmpeg is ready' } elseif ($Plan) { Install-FFmpeg } else { if ((Wait-Turn 'yosegi-ffmpeg' 'FFmpeg is being installed already. Waiting for that...') -and (& $ready)) { 'FFmpeg is ready' } else { Install-FFmpeg } }
}
if ($Part -eq 'ffmpeg') { exit 0 }

# Separation runs Demucs in a Python environment of its own, so it cannot disturb other programs. The app looks for it in the same order.
$check = 'import torch, soxr, numpy, demucs.htdemucs; print(torch.cuda.is_available())'
function Test-Python([string]$exe) { if (Test-Path $exe) { & $exe -I -c $check 2>$null } }
if ($env:YOSEGI_PYTHON) {
    $gpu = Test-Python $env:YOSEGI_PYTHON
    if ($gpu) { 'Separation is ready, in the Python that YOSEGI_PYTHON names'; exit 0 }
    "YOSEGI_PYTHON names $($env:YOSEGI_PYTHON), which cannot run Demucs. Yosegi does not change a Python of your own. Remove the variable, then try again."; exit 1
}
$folder = Join-Path $data 'python'; $gpu = Test-Python (Join-Path $folder 'Scripts\python.exe')
if ($gpu -and -not $Update) { "Separation is ready, graphics card $(if ("$gpu" -eq 'True') { 'in use' } else { 'not used' })"; exit 0 }

$mutex = New-Object Threading.Mutex($false, 'yosegi-setup'); try { $free = $mutex.WaitOne(0) } catch [Threading.AbandonedMutexException] { $free = $true }
if (-not $free) { 'Separation is already being set up'; exit 1 }

function Find-Python {
    foreach ($v in '3.12', '3.13', '3.11') { if (Test-Tool py) { $p = & py "-$v" -I -c 'import sys; print(sys.executable)' 2>$null; if ($LASTEXITCODE -eq 0 -and $p) { return "$p".Trim() } } }
    $p = Join-Path $env:LOCALAPPDATA 'Programs\Python\Python312\python.exe'; if (Test-Path $p) { return $p }
}
$base = Find-Python
if (-not $base) { Install-Package 'Python 3.12' 'Python.Python.3.12'; $base = Find-Python; if (-not $base) { if ($Plan) { $base = 'python' } else { 'Python was installed but cannot be found yet. Restart Yosegi and try again.'; exit 1 } } }

$nvidia = -not $Cpu -and [bool](Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Where-Object Name -match 'NVIDIA')
$kind = if ($nvidia) { 'cu126' } else { 'cpu' }; $index = "https://download.pytorch.org/whl/$kind"; $room = if ($nvidia) { 9 } else { 3 }
$drive = Get-PSDrive -Name (Split-Path $data -Qualifier).TrimEnd(':') -ErrorAction SilentlyContinue
if ($drive -and $drive.Free -lt $room * 1GB) { "There is not enough room on drive $($drive.Name). Separation needs about $room GB."; exit 1 }

# Everything is put together beside its place and moved there once it works. An attempt that was interrupted goes on from where it was, and never stands in for one that is ready.
$new = "$folder.new"; $python = Join-Path $new 'Scripts\python.exe'
if (-not $Plan -and (Test-Path $new)) { $ok = $null; if (Test-Path $python) { $ok = & $python -I -c 'import pip; print(1)' 2>$null }; if (-not $ok) { Remove-Item $new -Recurse -Force } }
if (-not (Test-Path $python)) { Invoke-Step 'Preparing Python' $base @('-I', '-m', 'venv', $new) }
"This downloads about $(if ($nvidia) { '3 GB' } else { '400 MB' })."
# The lists name every package with its version and the SHA-256 of its files. pip refuses a file that is any other, looks for nothing that is not in them, and takes only packages that are ready to use, so that none runs a program of its own now.
$pip = '-m', 'pip', 'install', '--disable-pip-version-check', '--progress-bar', 'off', '--no-input', '--require-hashes', '--no-deps', '--only-binary', ':all:'
Invoke-Step 'Downloading PyTorch' $python ($pip + @('--index-url', $index, '-r', (Join-Path $PSScriptRoot "requirements-$kind.txt")))
Invoke-Step 'Downloading Demucs' $python ($pip + @('-r', (Join-Path $PSScriptRoot 'requirements.txt')))
if ($Plan) { exit 0 }
$gpu = Test-Python $python
if (-not $gpu) { 'Separation could not be set up'; exit 1 }
$old = "$folder.old"; if (Test-Path $old) { Remove-Item $old -Recurse -Force -ErrorAction SilentlyContinue }
try { if (Test-Path $folder) { Rename-Item $folder $old -ErrorAction Stop }; Rename-Item $new $folder -ErrorAction Stop }
catch { if (-not (Test-Path $folder) -and (Test-Path $old)) { Rename-Item $old $folder }; "Separation could not be put in its place: $($_.Exception.Message)"; exit 1 }
if (Test-Path $old) { Remove-Item $old -Recurse -Force -ErrorAction SilentlyContinue }
'Separation is ready. The first run downloads the model.'
