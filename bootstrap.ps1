param([string]$SevenZipPath)

# Fetches the two dependencies the build needs but that are not kept in the repo:
# the foobar2000 SDK and the WTL headers.
#
#   powershell -ExecutionPolicy Bypass -File bootstrap.ps1

$ErrorActionPreference = "Stop"
$ProgressPreference = 'SilentlyContinue'
$root = $PSScriptRoot

$sdkUrl = "https://www.foobar2000.org/downloads/SDK-2026-10-01.7z"
$wtlUrl = "https://www.nuget.org/api/v2/package/wtl/10.0.10320"

function Get-SevenZip {
    if ($SevenZipPath) {
        if (-not (Test-Path -LiteralPath $SevenZipPath -PathType Leaf)) { throw '7-Zip executable not found.' }
        return (Resolve-Path -LiteralPath $SevenZipPath).Path
    }
    $command = Get-Command 7z.exe,7za.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }
    foreach ($directory in @($env:ProgramW6432, $env:ProgramFiles, ${env:ProgramFiles(x86)}) | Select-Object -Unique) {
        if (-not $directory) { continue }
        $candidate = Join-Path $directory '7-Zip\7z.exe'
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    throw '7-Zip is required to extract dependencies. Install 7-Zip or put 7z.exe on PATH.'
}

function Test-DependencyFiles {
    param([string]$Directory, [string[]]$Files)
    if (Test-Path -LiteralPath (Join-Path $Directory '.bootstrap-incomplete')) { return $false }
    foreach ($file in $Files) {
        $path = Join-Path $Directory $file
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return $false }
        if ((Get-Item -LiteralPath $path).Length -eq 0) { return $false }
    }
    return $true
}

function Expand-DependencyArchive {
    param([string]$Tool, [string]$Archive, [string]$Directory, [ValidateSet('7z', 'zip')][string]$Format)
    & $Tool x "-t$Format" -y -bso0 -bsp0 "-o$Directory" $Archive | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Dependency extraction failed (7-Zip exit code $LASTEXITCODE)." }
}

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

if (Test-DependencyFiles "$root\sdk" $sdkFiles) {
    Write-Host "SDK already present, skipping."
} else {
    $sevenZip = Get-SevenZip
    Write-Host "Downloading foobar2000 SDK..."
    Invoke-WebRequest -Uri $sdkUrl -OutFile "$root\SDK.7z" -UserAgent "Mozilla/5.0"
    New-Item -ItemType Directory -Force -Path "$root\sdk" | Out-Null
    $marker = "$root\sdk\.bootstrap-incomplete"
    Set-Content -LiteralPath $marker -Value 'SDK extraction in progress'
    Expand-DependencyArchive $sevenZip "$root\SDK.7z" "$root\sdk" '7z'
    Remove-Item -LiteralPath $marker
    if (-not (Test-DependencyFiles "$root\sdk" $sdkFiles)) {
        Set-Content -LiteralPath $marker -Value 'SDK files missing'
        throw 'SDK archive is missing required build files.'
    }
    Remove-Item -LiteralPath "$root\SDK.7z"
}

if (Test-DependencyFiles "$root\wtl" $wtlFiles) {
    Write-Host "WTL already present, skipping."
} else {
    $sevenZip = Get-SevenZip
    Write-Host "Downloading WTL..."
    Invoke-WebRequest -Uri $wtlUrl -OutFile "$root\wtl.nupkg"
    New-Item -ItemType Directory -Force -Path "$root\wtl" | Out-Null
    $marker = "$root\wtl\.bootstrap-incomplete"
    Set-Content -LiteralPath $marker -Value 'WTL extraction in progress'
    Expand-DependencyArchive $sevenZip "$root\wtl.nupkg" "$root\wtl" 'zip'
    Remove-Item -LiteralPath $marker
    if (-not (Test-DependencyFiles "$root\wtl" $wtlFiles)) {
        Set-Content -LiteralPath $marker -Value 'WTL files missing'
        throw 'WTL archive is missing required headers.'
    }
    Remove-Item -LiteralPath "$root\wtl.nupkg"
}

Write-Host ""
Write-Host "Done. Build with:"
Write-Host "  .\build.ps1"
