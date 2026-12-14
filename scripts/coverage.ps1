<#
.SYNOPSIS
  Run the unit tests under OpenCppCoverage and write a coverage report.

.DESCRIPTION
  Coverage is measured on the source files that are compiled into the unit tests: src\logic.c and
  src\hash.c (the code that makes decisions, with no Windows calls). The display-switching and installer
  code needs real hardware, so it is covered by the integration test and by hand instead.

  Outputs (in build\):  coverage.xml (Cobertura), coverage-html\ (browsable report), coverage.json
  (a shields.io "endpoint" badge file).

.PARAMETER InstallTool
  Install OpenCppCoverage with Chocolatey if it is missing (used by CI).
#>
param([switch]$InstallTool)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $root

function Find-Tool {
    $c = Get-Command OpenCppCoverage -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($p in "$env:ProgramFiles\OpenCppCoverage\OpenCppCoverage.exe", "${env:ProgramFiles(x86)}\OpenCppCoverage\OpenCppCoverage.exe") {
        if (Test-Path $p) { return $p }
    }
    return $null
}

$tool = Find-Tool
if (-not $tool -and $InstallTool) {
    choco install opencppcoverage -y --no-progress | Out-Host
    $tool = Find-Tool
}
if (-not $tool) {
    throw "OpenCppCoverage not found. Install it from https://github.com/OpenCppCoverage/OpenCppCoverage/releases (or run with -InstallTool if you have Chocolatey)."
}

cmd /c ".\build.bat test" | Out-Host      # builds build\tests.exe with debug info, and runs the tests once
if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }

$xml = Join-Path $root 'build\coverage.xml'
$html = Join-Path $root 'build\coverage-html'
& $tool --quiet --sources "$root\src" --export_type "cobertura:$xml" --export_type "html:$html" -- "$root\build\tests.exe" | Out-Host
if (-not (Test-Path $xml)) { throw "coverage report was not produced" }

[xml]$report = Get-Content $xml
$percent = [math]::Round([double]$report.coverage.'line-rate' * 100, 1)

Write-Host "`nLine coverage by file"
$report.coverage.packages.package.classes.class | ForEach-Object {
    "{0,6:N1}%  {1}" -f ([double]$_.'line-rate' * 100), $_.filename
} | Sort-Object | Out-Host
Write-Host ("{0,6:N1}%  TOTAL" -f $percent)

$color = if ($percent -ge 90) { 'brightgreen' } elseif ($percent -ge 75) { 'green' } elseif ($percent -ge 60) { 'yellow' } else { 'red' }
$badge = [ordered]@{ schemaVersion = 1; label = 'coverage'; message = "$([math]::Round($percent))%"; color = $color }
$badge | ConvertTo-Json | Set-Content (Join-Path $root 'build\coverage.json') -Encoding ascii
Write-Host "`nHTML report: $html\index.html"
