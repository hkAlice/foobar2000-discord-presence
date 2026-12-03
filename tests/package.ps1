param([string]$Component)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$version = & (Join-Path $projectRoot 'scripts\get-version.ps1')
if (-not $Component) { $Component = Join-Path $projectRoot "build\release\$version\universal\foo_discord_presence-$version.fb2k-component" }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::OpenRead($Component)
try {
    $expected = @(
        @{ Entry = 'foo_discord_presence.dll'; Platform = 'Win32'; Machine = 0x014c },
        @{ Entry = 'x64/foo_discord_presence.dll'; Platform = 'x64'; Machine = 0x8664 }
    )
    if ($zip.Entries.Count -ne 3 -or -not $zip.GetEntry('LICENSE.txt')) { throw 'Expected two DLLs and LICENSE.txt.' }
    foreach ($payload in $expected) {
        $entry = $zip.GetEntry($payload.Entry)
        if (-not $entry) { throw "Missing $($payload.Entry)." }
        $stream = $entry.Open()
        $buffer = [System.IO.MemoryStream]::new()
        try { $stream.CopyTo($buffer); $bytes = $buffer.ToArray() } finally { $stream.Dispose(); $buffer.Dispose() }
        $pe = [BitConverter]::ToInt32($bytes, 0x3c)
        if ([BitConverter]::ToUInt16($bytes, $pe + 4) -ne $payload.Machine) { throw "Wrong architecture: $($payload.Entry)" }
        $sha = [System.Security.Cryptography.SHA256]::Create()
        try { $packagedHash = [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','') } finally { $sha.Dispose() }
        $source = Join-Path $projectRoot "build\$($payload.Platform)-Release\foo_discord_presence.dll"
        if ($packagedHash -ne (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash) { throw "Stale DLL: $($payload.Entry)" }
    }
    $licenseStream = $zip.GetEntry('LICENSE.txt').Open()
    $reader = [System.IO.StreamReader]::new($licenseStream)
    try { $license = $reader.ReadToEnd() } finally { $reader.Dispose() }
    if ($license -ne (Get-Content -LiteralPath (Join-Path $projectRoot 'LICENSE') -Raw)) { throw 'License mismatch.' }
} finally { $zip.Dispose() }
$manifest = Get-Content -LiteralPath (Join-Path (Split-Path -Parent $Component) 'SHA256SUMS.txt') -Raw
$digest = (Get-FileHash -LiteralPath $Component -Algorithm SHA256).Hash.ToLowerInvariant()
if ($manifest.Trim() -ne "$digest  $([System.IO.Path]::GetFileName($Component))") { throw 'Checksum mismatch.' }
Write-Host 'PASS universal package: x86, x64, license, build hashes, SHA256SUMS'
