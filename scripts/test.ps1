<#
.SYNOPSIS
  Build everything and run all the tests: unit tests, then the dry-run integration test.
  Nothing here changes your displays.
#>
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
Set-Location $root

function Step($name, [scriptblock]$body) {
    Write-Host "`n=== $name ===" -ForegroundColor Cyan
    & $body
    if ($LASTEXITCODE -ne 0) { Write-Host "FAILED: $name" -ForegroundColor Red; exit $LASTEXITCODE }
}

Step 'Build'              { cmd /c ".\build.bat" }
Step 'Unit tests'         { cmd /c ".\build.bat test" }
Step 'Integration (dry run, simulated Steam stream)' { powershell -NoProfile -ExecutionPolicy Bypass -File "tests\integration\dryrun.ps1" }

Write-Host "`nAll tests passed." -ForegroundColor Green
