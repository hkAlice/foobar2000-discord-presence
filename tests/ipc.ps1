param([ValidateSet('x86', 'x64')][string]$Architecture = 'x64')

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'compiler.ps1')
Initialize-TestCompiler $Architecture
$testOutput = Join-Path $projectRoot "build\tests\$Architecture"
New-Item -ItemType Directory -Force -Path $testOutput | Out-Null
Push-Location $testOutput
try {
    $source = Join-Path $projectRoot 'foo_discord_presence'
    & cl.exe /nologo /EHsc /std:c++17 /W4 /WX /utf-8 /DUNICODE /D_UNICODE "/I$source" `
        (Join-Path $PSScriptRoot 'ipc_tests.cpp') (Join-Path $source 'discord_ipc.cpp') /Fe:ipc_tests.exe
    if ($LASTEXITCODE -ne 0) { throw 'IPC test build failed.' }
    Assert-TestArchitecture (Join-Path $testOutput 'ipc_tests.exe') $Architecture
    & .\ipc_tests.exe
    if ($LASTEXITCODE -ne 0) { throw 'IPC tests failed.' }
} finally { Pop-Location }
