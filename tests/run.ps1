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
        (Join-Path $PSScriptRoot 'core_tests.cpp') (Join-Path $source 'folder_filter.cpp') `
        (Join-Path $PSScriptRoot 'artwork_tests.cpp') (Join-Path $source 'artwork_catalogue.cpp') `
        (Join-Path $source 'presence_model.cpp') (Join-Path $source 'presence_worker.cpp') /Fe:core_tests.exe
    if ($LASTEXITCODE -ne 0) { throw 'Test build failed.' }
    Assert-TestArchitecture (Join-Path $testOutput 'core_tests.exe') $Architecture
    & .\core_tests.exe
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
} finally { Pop-Location }
