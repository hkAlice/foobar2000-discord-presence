$ErrorActionPreference = 'Stop'
$versionHeader = Join-Path (Split-Path -Parent $PSScriptRoot) 'foo_discord_presence\version.h'
$match = [regex]::Match((Get-Content -LiteralPath $versionHeader -Raw),
    '(?m)^#define DPRESENCE_VERSION "(\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?)"\s*$')
if (-not $match.Success) { throw 'Missing or invalid DPRESENCE_VERSION.' }
$match.Groups[1].Value
