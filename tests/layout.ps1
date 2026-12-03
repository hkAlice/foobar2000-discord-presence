param([ValidateSet('x86', 'x64')][string]$Architecture = 'x64')

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$platform = if ($Architecture -eq 'x86') { 'Win32' } else { 'x64' }
$component = Join-Path $projectRoot "build\$platform-Release\foo_discord_presence.dll"
if (-not (Test-Path -LiteralPath $component)) { throw 'Build the component first with build.ps1.' }
. (Join-Path $PSScriptRoot 'compiler.ps1')
Initialize-TestCompiler $Architecture
$testOutput = Join-Path $projectRoot "build\tests\$Architecture"
New-Item -ItemType Directory -Force -Path $testOutput | Out-Null
Push-Location $testOutput
try {
    $source = Join-Path $projectRoot 'foo_discord_presence'
    & cl.exe /nologo /EHsc /std:c++17 /W4 /WX /utf-8 /DUNICODE /D_UNICODE "/I$source" `
        (Join-Path $PSScriptRoot 'layout_tests.cpp') /Fe:layout_tests.exe user32.lib gdi32.lib comctl32.lib
    if ($LASTEXITCODE -ne 0) { throw 'Layout test build failed.' }
    Assert-TestArchitecture (Join-Path $testOutput 'layout_tests.exe') $Architecture
    & .\layout_tests.exe $component
    if ($LASTEXITCODE -ne 0) { throw 'Layout tests failed.' }
} finally { Pop-Location }
