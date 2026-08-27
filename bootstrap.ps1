# Fetches the two dependencies the build needs but that are not kept in the repo:
# the foobar2000 SDK and the WTL headers.
#
#   powershell -ExecutionPolicy Bypass -File bootstrap.ps1

$ErrorActionPreference = "Stop"
$root = $PSScriptRoot

$sdkUrl = "https://www.foobar2000.org/downloads/SDK-2025-03-07.7z"
$wtlUrl = "https://www.nuget.org/api/v2/package/wtl/10.0.10320"

# bsdtar ships with Windows and reads both .7z and .zip.
$tar = "$env:SystemRoot\System32\tar.exe"

if (Test-Path "$root\sdk\foobar2000") {
    Write-Host "SDK already present, skipping."
} else {
    Write-Host "Downloading foobar2000 SDK..."
    Invoke-WebRequest -Uri $sdkUrl -OutFile "$root\SDK.7z" -UserAgent "Mozilla/5.0"
    New-Item -ItemType Directory -Force -Path "$root\sdk" | Out-Null
    & $tar -xf "$root\SDK.7z" -C "$root\sdk"
    Remove-Item "$root\SDK.7z"
}

if (Test-Path "$root\wtl\lib\native\include\atlapp.h") {
    Write-Host "WTL already present, skipping."
} else {
    Write-Host "Downloading WTL..."
    Invoke-WebRequest -Uri $wtlUrl -OutFile "$root\wtl.nupkg"
    New-Item -ItemType Directory -Force -Path "$root\wtl" | Out-Null
    & $tar -xf "$root\wtl.nupkg" -C "$root\wtl"
    Remove-Item "$root\wtl.nupkg"
}

Write-Host ""
Write-Host "Done. Build with:"
Write-Host "  msbuild foo_discord_presence.sln /p:Configuration=Release /p:Platform=x64 ``"
Write-Host "    /p:PlatformToolset=v143 /p:ForceImportBeforeCppTargets=`"$root\build.props`""
