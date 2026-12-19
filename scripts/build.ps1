param([switch]$SkipWeb)
$ErrorActionPreference = 'Stop'
$env:PYTHONUTF8 = '1'
$scriptPath = Join-Path $PSScriptRoot 'build.py'
$extraArgs = @()
if ($SkipWeb) { $extraArgs += '--skip-web' }
python -X utf8 $scriptPath @extraArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
