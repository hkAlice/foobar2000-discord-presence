function Initialize-TestCompiler {
    param([ValidateSet('x86', 'x64')][string]$Architecture)
    if ($env:VSCMD_ARG_TGT_ARCH -eq $Architecture -and (Get-Command cl.exe -ErrorAction SilentlyContinue)) { return }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vsPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsPath) { throw 'Visual C++ Build Tools are required.' }
    # Re-entering DevShell otherwise repeatedly appends paths and can exceed cmd's
    # environment-line limit when tests switch architecture in the same pid
    foreach ($name in 'PATH', 'INCLUDE', 'LIB', 'LIBPATH') {
        $value = [Environment]::GetEnvironmentVariable($name, 'Process')
        if ($value) {
            [Environment]::SetEnvironmentVariable($name, (($value -split ';' | Select-Object -Unique) -join ';'), 'Process')
        }
    }
    Import-Module (Join-Path $vsPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vsPath -SkipAutomaticLocation -DevCmdArguments "-arch=$Architecture -host_arch=x64" | Out-Null
    if ($env:VSCMD_ARG_TGT_ARCH -ne $Architecture) { throw "Could not select $Architecture compiler." }
}

function Assert-TestArchitecture {
    param([string]$Executable, [ValidateSet('x86', 'x64')][string]$Architecture)
    $bytes = [System.IO.File]::ReadAllBytes($Executable)
    $pe = [BitConverter]::ToInt32($bytes, 0x3c)
    $expected = if ($Architecture -eq 'x86') { 0x014c } else { 0x8664 }
    if ([BitConverter]::ToUInt16($bytes, $pe + 4) -ne $expected) { throw "Test executable is not $Architecture." }
}
