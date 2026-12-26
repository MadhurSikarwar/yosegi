# Runs a program in CI, keeps all it says in a file, and if it fails repeats the lines that say why as notes on the run, where everybody can read them.
# Usage: ci-run.ps1 -Log name.log program arguments
param([string]$Log)
$rest = @($args | Select-Object -Skip 1); $shown = 0
# Select-Object -First would end the program as soon as it has enough lines.
& $args[0] @rest 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $Log | ForEach-Object { if ($shown -lt 80 -and $_ -cmatch 'FAIL|threw|passed|error:|error C|runtime error|SUMMARY|blocks,|DONE|^Ran |FAILED') { $shown++; $_ } }
$code = $LASTEXITCODE; if ($code -eq 0) { exit 0 }
# Capital letters count: there are tests with "failing" in their names.
$why = @(Select-String -Path $Log -CaseSensitive -Pattern 'FAIL|threw|(fatal )?error( [A-Z]+[0-9]+)?:|runtime error|ERROR: |CMake Error|SUMMARY|undefined symbol|unresolved|#\d+ .*yosegi[\\/](src|tests)[\\/]|(freed|allocated) by thread' | Select-Object -First 9 | ForEach-Object { $_.Line.Trim() }); if (-not $why) { $why = @(Get-Content $Log -Tail 9 | Where-Object { $_.Trim() }) }
foreach ($l in $why) { "::error title=$Log::$($l.Substring(0, [Math]::Min(400, $l.Length)) -replace '%', '%25')" }
exit $code
