$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$sevenZip = (Get-Command 7z.exe -CommandType Application -ErrorAction SilentlyContinue).Source
if (-not $sevenZip) { $sevenZip = Join-Path $env:ProgramFiles '7-Zip\7z.exe' }
if (-not (Test-Path -LiteralPath $sevenZip -PathType Leaf)) { throw '7-Zip is required for this test.' }
$testRoot = Join-Path $projectRoot "build\tests\bootstrap-$([guid]::NewGuid().ToString('N'))"
$sdkSource = Join-Path $testRoot 'SDK source'
$wtlSource = Join-Path $testRoot 'WTL source'
$sdkFiles = @(
    'foobar2000\SDK\foobar2000.h',
    'foobar2000\SDK\foobar2000_SDK.vcxproj',
    'foobar2000\helpers\foobar2000_sdk_helpers.vcxproj',
    'foobar2000\foobar2000_component_client\foobar2000_component_client.vcxproj',
    'foobar2000\shared\shared-Win32.lib',
    'foobar2000\shared\shared-x64.lib',
    'pfc\pfc.vcxproj',
    'libPPUI\libPPUI.vcxproj'
)
$wtlFiles = @('lib\native\include\atlapp.h', 'lib\native\include\atlctrls.h', 'lib\native\include\atlcrack.h')
foreach ($fixture in @(@{ Root = $sdkSource; Files = $sdkFiles }, @{ Root = $wtlSource; Files = $wtlFiles })) {
    foreach ($relative in $fixture.Files) {
        $path = Join-Path $fixture.Root $relative
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
        Set-Content -LiteralPath $path -Value "fixture: $relative"
    }
}
$sdkArchive = Join-Path $testRoot 'SDK fixture.7z'
$wtlArchive = Join-Path $testRoot 'WTL fixture.nupkg'
Push-Location $sdkSource
try {
    & $sevenZip a -t7z -m0=LZMA -bso0 -bsp0 $sdkArchive '.\*' | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Cannot create LZMA fixture.' }
} finally { Pop-Location }
Push-Location $wtlSource
try {
    & $sevenZip a -tzip -bso0 -bsp0 $wtlArchive '.\*' | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Cannot create ZIP fixture.' }
} finally { Pop-Location }

$bootstrapFixture = @{ Sdk = $sdkArchive; Wtl = $wtlArchive; Downloads = 0; CorruptSdk = $false }
function Invoke-WebRequest {
    param([uri]$Uri, [string]$OutFile, [string]$UserAgent)
    ++$bootstrapFixture.Downloads
    if ($Uri.AbsoluteUri -like '*SDK-*.7z') {
        if ($bootstrapFixture.CorruptSdk) { Set-Content -LiteralPath $OutFile -Value 'corrupt archive' }
        else { Copy-Item -LiteralPath $bootstrapFixture.Sdk -Destination $OutFile -Force }
    } elseif ($Uri.AbsoluteUri -like '*nuget.org*') {
        Copy-Item -LiteralPath $bootstrapFixture.Wtl -Destination $OutFile -Force
    } else { throw "Unexpected test download: $Uri" }
}

$freshRoot = Join-Path $testRoot 'fresh checkout with spaces'
New-Item -ItemType Directory -Force -Path (Join-Path $freshRoot 'sdk\foobar2000') | Out-Null
$freshScript = Join-Path $freshRoot 'bootstrap.ps1'
Copy-Item -LiteralPath (Join-Path $projectRoot 'bootstrap.ps1') -Destination $freshScript
& $freshScript -SevenZipPath $sevenZip
if ($bootstrapFixture.Downloads -ne 2) { throw 'Partial SDK directory was incorrectly reused.' }
foreach ($relative in $sdkFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $freshRoot "sdk\$relative") -PathType Leaf)) { throw "SDK file missing: $relative" }
}
foreach ($relative in $wtlFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $freshRoot "wtl\$relative") -PathType Leaf)) { throw "WTL header missing: $relative" }
}
Write-Host 'PASS fresh LZMA SDK and ZIP WTL extraction, including paths with spaces'

& $freshScript -SevenZipPath (Join-Path $testRoot 'missing-7z.exe')
if ($bootstrapFixture.Downloads -ne 2) { throw 'Ready dependencies were downloaded again.' }
Write-Host 'PASS cached dependencies need neither downloads nor an archiver'

$retryRoot = Join-Path $testRoot 'retry checkout'
New-Item -ItemType Directory -Force -Path $retryRoot | Out-Null
$retryScript = Join-Path $retryRoot 'bootstrap.ps1'
Copy-Item -LiteralPath (Join-Path $projectRoot 'bootstrap.ps1') -Destination $retryScript
$bootstrapFixture.CorruptSdk = $true
$failed = $false
try { & $retryScript -SevenZipPath $sevenZip } catch { $failed = $true }
if (-not $failed) { throw 'Corrupt archive was accepted.' }
if (-not (Test-Path -LiteralPath (Join-Path $retryRoot 'sdk\.bootstrap-incomplete'))) { throw 'Incomplete extraction was not marked.' }
$bootstrapFixture.CorruptSdk = $false
& $retryScript -SevenZipPath $sevenZip
if ($bootstrapFixture.Downloads -ne 5) { throw 'Failed extraction was not downloaded again.' }
if (Test-Path -LiteralPath (Join-Path $retryRoot 'sdk\.bootstrap-incomplete')) { throw 'Successful retry remains incomplete.' }
Write-Host 'PASS corrupt archive failure and clean retry'
