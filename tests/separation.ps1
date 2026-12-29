# Tries what the setup of separation has installed: whether it needs anything of this computer, and whether it separates sound. It downloads a model of 84 MB, so it only runs in CI.
# Usage: separation.ps1 home-of-Yosegi folder-with-separate.py
param([Parameter(Mandatory, Position = 0)][string]$Data, [Parameter(Mandatory, Position = 1)][string]$Helper)
if (-not $env:CI) { throw 'This downloads a model. It only runs in CI.' }
$root = Split-Path $PSScriptRoot; $script:bad = 0; $python = "$Data\python\python.exe"; $env:YOSEGI_HOME = $Data
function Check([string]$what, [bool]$ok, $info = '') { if ($ok) { "ok   $what" } else { $script:bad++; "FAIL $what  [$info]" } }

Check 'there is a Python of its own' (Test-Path $python); Check 'and nothing of the way there is left' (-not (Get-ChildItem $Data | Where-Object Name -match '^python-|\.new$|\.old$')) "$((Get-ChildItem $Data).Name)"
# The computers of GitHub have the runtime of Visual C++, and a new Windows does not. So what counts is which file was taken. Everything that is loaded has to come from Yosegi's folder or be a part of Windows, and the runtime must not come from Windows.
$loaded = & $python -I -c "import torch, soxr, numpy, demucs.htdemucs, os; os.system('')
import ctypes, ctypes.wintypes as w
k = ctypes.WinDLL('kernel32'); p = ctypes.WinDLL('psapi'); k.GetCurrentProcess.restype = w.HANDLE; h = (w.HMODULE * 4096)(); n = w.DWORD(); p.EnumProcessModules.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD, ctypes.c_void_p]; p.EnumProcessModules(k.GetCurrentProcess(), h, ctypes.sizeof(h), ctypes.byref(n)); k.GetModuleFileNameW.argtypes = [w.HMODULE, w.LPWSTR, w.DWORD]
b = ctypes.create_unicode_buffer(2000)
for m in h[: n.value // ctypes.sizeof(w.HMODULE)]:
    k.GetModuleFileNameW(m, b, 2000); print(b.value)"
Check 'PyTorch and Demucs can be loaded' ($LASTEXITCODE -eq 0 -and @($loaded).Count -gt 20) $LASTEXITCODE; $runtime = @($loaded | Where-Object { (Split-Path $_ -Leaf) -match '^(msvcp|vcruntime|concrt|vcomp|vccorlib)\d+(_\d+|_atomic_wait|_codecvt_ids)?\.dll$' }); "     $($runtime -join "`n     ")"
Check 'the runtime of Visual C++ is its own' ($runtime.Count -ge 3 -and -not ($runtime | Where-Object { $_ -notlike "$Data\*" })) "$runtime"; Check 'and comes from Microsoft' (-not ($runtime | Get-AuthenticodeSignature | Where-Object { $_.Status -ne 'Valid' -or $_.SignerCertificate.Subject -notmatch 'O=Microsoft Corporation' }))
# Windows Defender looks into every program that runs, with a file of its own.
$other = @($loaded | Where-Object { $_ -notlike "$Data\*" -and $_ -notlike "$env:SystemRoot\*" -and $_ -notlike "$env:ProgramData\Microsoft\Windows Defender\Platform\*" }); Check 'and nothing else comes from this computer' ($other.Count -eq 0) "$other"

# Strokes, a drone and a voice, made up here, through the same command as in Yosegi.
$work = Join-Path $env:RUNNER_TEMP ('separation-' + [guid]::NewGuid().ToString('N').Substring(0, 8)); New-Item -ItemType Directory "$work\out" | Out-Null; & $python -I "$root\scripts\compare_stems.py" make "$work\in.f32" 15; Check 'there is something to separate' ($LASTEXITCODE -eq 0 -and (Test-Path "$work\in.f32"))
foreach ($model in 'htdemucs', 'scnet') { # one network from the package of Demucs, and one of Yosegi's own
$t = [Diagnostics.Stopwatch]::StartNew(); $said = & $python -I -u "$Helper\separate.py" "$work\in.f32" 2 48000 $model cpu 1 "$work\out"; Check "$model separates" ($LASTEXITCODE -eq 0) "$($said | Select-Object -Last 3)"; "     15 seconds of sound with $model in $([int]$t.Elapsed.TotalSeconds) s, with the download of the model"
& $python -I -c "import sys, numpy as np
x = np.fromfile(sys.argv[1] + '/in.f32', '<f4'); s = {n: np.fromfile(sys.argv[1] + '/out/' + n + '.f32', '<f4') for n in ('vocals', 'drums', 'bass', 'other')}
assert all(len(v) == len(x) and np.isfinite(v).all() for v in s.values()), {n: len(v) for n, v in s.items()}
left = 10 * np.log10(np.square(x - sum(s.values())).mean() / np.square(x).mean()); print('     all stems together differ from the song by %.1f dB;' % left, ', '.join('%s %.1f dB' % (n, 10 * np.log10(np.square(v).mean() / np.square(x).mean() + 1e-12)) for n, v in s.items()))
sys.exit(0 if left < -15 and sum(np.square(v).mean() > 1e-4 * np.square(x).mean() for v in s.values()) >= 2 else 1)" $work; Check 'the stems are whole, and together they are the song' ($LASTEXITCODE -eq 0)
}
if ($bad) { "$bad PROBLEMS"; exit 1 }; 'separation works'; exit 0
