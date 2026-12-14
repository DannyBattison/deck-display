<#
.SYNOPSIS
  CI helper: publish build\DeckDisplay.exe as a GitHub release tagged v<VERSION>.<run number>.
  Needs GH_TOKEN (the workflow token), GITHUB_RUN_NUMBER and GITHUB_SHA, and the gh CLI (preinstalled on GitHub runners).
#>
param([string]$Exe = 'build\DeckDisplay.exe')
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')

$ver = (Get-Content VERSION -Raw).Trim()
$tag = "v$ver.$env:GITHUB_RUN_NUMBER"

$dist = New-Item -ItemType Directory -Force dist
Copy-Item $Exe (Join-Path $dist 'DeckDisplay.exe') -Force
$hash = (Get-FileHash (Join-Path $dist 'DeckDisplay.exe') -Algorithm SHA256).Hash.ToLower()
"$hash  DeckDisplay.exe" | Set-Content (Join-Path $dist 'DeckDisplay.exe.sha256') -Encoding ascii

$notes = @"
Download **DeckDisplay.exe** and run it. The first run offers to install the virtual display driver and to start with Windows.

SHA-256: ``$hash``

See the [README](https://github.com/$env:GITHUB_REPOSITORY#readme) for setup and the recommended Steam settings.
"@

gh release create $tag (Join-Path $dist 'DeckDisplay.exe') (Join-Path $dist 'DeckDisplay.exe.sha256') `
    --title "DeckDisplay $tag" --notes $notes --generate-notes --target $env:GITHUB_SHA
if ($LASTEXITCODE -ne 0) { throw "gh release create failed" }
Write-Host "released $tag"
