<#
.SYNOPSIS
  CI helper: publish build\coverage.json to the "badges" branch so the README's shields.io badge can read it.
  Pushes to a separate branch only, so it never triggers a release.
#>
$ErrorActionPreference = 'Stop'
$repo = $env:GITHUB_REPOSITORY
$token = $env:GH_TOKEN
if (-not $repo -or -not $token) { throw 'GITHUB_REPOSITORY and GH_TOKEN must be set' }

$json = Join-Path $PSScriptRoot '..\build\coverage.json'
if (-not (Test-Path $json)) { throw 'build\coverage.json not found - run scripts\coverage.ps1 first' }

$work = Join-Path ([IO.Path]::GetTempPath()) ('badges-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $work | Out-Null
$auth = 'AUTHORIZATION: basic ' + [Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes("x-access-token:$token"))
$url = "https://github.com/$repo.git"

git -C $work init -q
git -C $work remote add origin $url
git -C $work config user.name 'github-actions[bot]'
git -C $work config user.email '41898282+github-actions[bot]@users.noreply.github.com'
git -C $work -c "http.extraheader=$auth" fetch origin badges 2>$null
if ($LASTEXITCODE -eq 0) { git -C $work checkout -q -B badges FETCH_HEAD } else { git -C $work checkout -q --orphan badges }

Copy-Item $json (Join-Path $work 'coverage.json') -Force
git -C $work add coverage.json
git -C $work diff --cached --quiet
if ($LASTEXITCODE -eq 0) { Write-Host 'coverage badge unchanged'; exit 0 }
git -C $work commit -q -m "Update coverage badge"
git -C $work -c "http.extraheader=$auth" push -q origin badges
Write-Host 'coverage badge published'
