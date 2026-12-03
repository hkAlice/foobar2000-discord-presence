param(
    [string]$PlatformToolset,
    [ValidateSet('x86', 'x64')][string[]]$Architecture = @('x86', 'x64')
)

$ErrorActionPreference = 'Stop'
$projectRoot = $PSScriptRoot
$version = & (Join-Path $projectRoot 'scripts\get-version.ps1')
$architectures = @($Architecture | Select-Object -Unique)
if (-not $architectures.Count) { throw 'Select at least one architecture.' }
if (-not (Test-Path (Join-Path $projectRoot 'sdk\foobar2000\SDK\foobar2000.h'))) {
    throw 'SDK missing. Run bootstrap.ps1 or copy the SDK to sdk\.'
}
if (-not (Test-Path (Join-Path $projectRoot 'wtl\lib\native\include\atlapp.h'))) {
    throw 'WTL missing. Run bootstrap.ps1 or copy its Include contents to wtl\lib\native\include\.'
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) { throw 'Visual C++ Build Tools are required.' }
if (-not $PlatformToolset) {
    $vcRoot = Join-Path $vsPath 'MSBuild\Microsoft\VC'
    $vcVersion = Get-ChildItem -LiteralPath $vcRoot -Directory |
        Where-Object { $_.Name -match '^v\d+$' } |
        Sort-Object { [int]$_.Name.Substring(1) } -Descending | Select-Object -First 1
    $toolsetRoot = Join-Path $vcVersion.FullName 'Platforms\x64\PlatformToolsets'
    $PlatformToolset = (Get-ChildItem -LiteralPath $toolsetRoot -Directory |
        Where-Object { $_.Name -match '^v\d+$' } |
        Sort-Object { [int]$_.Name.Substring(1) } -Descending | Select-Object -First 1).Name
}
$msbuild = Join-Path $vsPath 'MSBuild\Current\Bin\MSBuild.exe'
$payloads = @()
foreach ($arch in $architectures) {
    $platform = if ($arch -eq 'x86') { 'Win32' } else { 'x64' }
    & $msbuild (Join-Path $projectRoot 'foo_discord_presence.sln') /m:1 /nodeReuse:false /nologo /verbosity:minimal `
        /p:Configuration=Release "/p:Platform=$platform" /p:PreferredToolArchitecture=x64 "/p:PlatformToolset=$PlatformToolset" `
        "/p:ForceImportBeforeCppTargets=$projectRoot\build.props" | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$arch component build failed." }
    $dll = Join-Path $projectRoot "build\$platform-Release\foo_discord_presence.dll"
    $bytes = [System.IO.File]::ReadAllBytes($dll)
    if ($bytes.Length -lt 64) { throw "Invalid $arch DLL." }
    $peOffset = [BitConverter]::ToInt32($bytes, 0x3c)
    if ($peOffset -lt 0 -or $peOffset + 6 -gt $bytes.Length -or [BitConverter]::ToUInt32($bytes, $peOffset) -ne 0x4550) {
        throw "Invalid $arch PE header."
    }
    $expected = if ($arch -eq 'x86') { 0x014c } else { 0x8664 }
    if ([BitConverter]::ToUInt16($bytes, $peOffset + 4) -ne $expected) { throw "Wrong architecture in $dll" }
    $entry = if ($arch -eq 'x86') { 'foo_discord_presence.dll' } else { 'x64/foo_discord_presence.dll' }
    $payloads += [pscustomobject]@{ Source = $dll; Entry = $entry }
}

$flavor = if ($architectures.Count -eq 2) { 'universal' } else { $architectures[0] }
$releaseDirectory = Join-Path $projectRoot "build\release\$version\$flavor"
New-Item -ItemType Directory -Force -Path $releaseDirectory | Out-Null
$suffix = if ($flavor -eq 'universal') { '' } else { "-$flavor" }
$component = Join-Path $releaseDirectory "foo_discord_presence-$version$suffix.fb2k-component"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$stream = [System.IO.File]::Open($component, [System.IO.FileMode]::Create)
try {
    $zip = [System.IO.Compression.ZipArchive]::new($stream, [System.IO.Compression.ZipArchiveMode]::Create, $true)
    try {
        foreach ($payload in $payloads) {
            [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $payload.Source, $payload.Entry) | Out-Null
        }
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $projectRoot 'LICENSE'), 'LICENSE.txt') | Out-Null
    } finally { $zip.Dispose() }
} finally { $stream.Dispose() }

$digest = (Get-FileHash -LiteralPath $component -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -LiteralPath (Join-Path $releaseDirectory 'SHA256SUMS.txt') -Encoding ascii `
    -Value "$digest  $([System.IO.Path]::GetFileName($component))"
Copy-Item -LiteralPath (Join-Path $projectRoot 'RELEASE_NOTES.md') -Destination $releaseDirectory -Force
if ($flavor -eq 'universal') {
    $dist = Join-Path $projectRoot 'dist'
    New-Item -ItemType Directory -Force -Path $dist | Out-Null
    Copy-Item -LiteralPath $component -Destination (Join-Path $dist 'foo_discord_presence.fb2k-component') -Force
}
Write-Host "Built $component"
[pscustomobject]@{ Version = $version; Component = $component; ReleaseDirectory = $releaseDirectory; Architecture = $architectures }
