# Runs the window tests in CI and says exactly what came of it: every failed check by its name, every limit of time that a watched build has missed, the exit code, and whether all groups came to their end.
# Usage: ci-window.ps1 -Log window.log program [-Watched]
#   -Watched: the build watches every access to memory. Limits of time and memory are named then and do not count, see tests/Watched.h. Everything else does, and so does whatever AddressSanitizer finds.
param([Parameter(Mandatory)][string]$Log, [Parameter(Mandatory, Position = 0)][string]$Program, [switch]$Watched)
$name = if ($Watched) { 'window with AddressSanitizer' } else { 'window' }
function Note([string]$kind, [string]$text) { "::$kind title=$name::$(($text.Trim() -replace '%', '%25') -replace '\s+', ' ')" }

& $Program *> $Log; $code = $LASTEXITCODE
$lines = @(Get-Content $Log | Where-Object { $_.Trim() }); $last = if ($lines) { $lines[-1] } else { '' }; $wrong = @()

# What the sanitizer has found comes first. It ends the program at once.
foreach ($l in $lines | Where-Object { $_ -cmatch 'ERROR: AddressSanitizer|SUMMARY: ' } | Select-Object -First 4) { $wrong += $l }
foreach ($l in $lines | Where-Object { $_ -cmatch '^FAIL ' }) { $wrong += $l }
# The program writes this line at its very end. Without it something has ended it before, whatever else the log says.
if ($last -cmatch '^(\d+) passed, (\d+) failed, (\d+) slow, (\d+) of (\d+) groups complete$') {
    $failed = [int]$Matches[2]; $slow = [int]$Matches[3]
    if ($Matches[4] -ne $Matches[5]) { $wrong += "Only $($Matches[4]) of $($Matches[5]) groups came to their end" }
    if ($failed -and -not $wrong) { $wrong += "$failed checks failed, and the log does not name them" }
    if ($slow -and -not $Watched) { $wrong += "$slow limits of time were missed and not counted as failures, in a build that is not watched" }
}
else { $wrong += "The program did not come to its end. The last it said: $last" }
if ($code -ne 0 -and -not $wrong) { $wrong += 'Everything passed, but the program did not end well' }

# What was measured where a shared computer gets in the way of measuring, also when it was good, so that a bad one can be compared.
foreach ($l in $lines | Where-Object { $_ -cmatch '^ +changing sizes: ' }) { Note 'notice' $l }
# GitHub shows ten notes of each kind for a step. The log has all of them, and is kept.
$missed = @($lines | Where-Object { $_ -cmatch '^SLOW ' } | ForEach-Object { $_.Substring(5) }); if ($missed) { Note 'notice' "Limits that mean nothing while every access is watched: $($missed -join '; ')" }
foreach ($w in $wrong | Select-Object -First 8) { Note 'error' $w }; if ($wrong.Count -gt 8) { Note 'error' "and $($wrong.Count - 8) more, see the log" }
$lines | Where-Object { $_ -cmatch '^FAIL |^SLOW | took ' }; Note $(if ($wrong) { 'error' } else { 'notice' }) "exit code $code. $last"
exit $(if ($wrong) { 1 } else { 0 })
