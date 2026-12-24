# Use a local checkout of Wicked Engine 755b51790c7d0e17032e5cf4c7f9127b91fbeb9a.
# Optional developer target. Run after scripts/build.ps1.
param([Parameter(Mandatory=$true)][string]$EngineRoot)
$ErrorActionPreference = 'Stop'
$engine = (Resolve-Path -LiteralPath $EngineRoot).Path
$root = Split-Path $PSScriptRoot -Parent
if (-not (Test-Path -LiteralPath "$root/build/worldbench_dx12_tests.exe")) { throw 'Build Worldbench first.' }
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio with Desktop development with C++.' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC C++ build tools were not found.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
# Import the environment produced by the trusted Visual Studio bootstrap script.
$bootstrap = 'call "' + $vcvars + '" >nul && set'
& $env:ComSpec /d /c $bootstrap | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') {
        # Git's inherited command-line config may contain meaningful empty values.
        # SetEnvironmentVariable(name, '') deletes them in Windows PowerShell 5.1.
        # The VS bootstrap does not own these variables; leave them untouched.
        if ($matches[1] -notlike 'GIT_CONFIG_*') {
            [Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
        }
    }
}

$msbuild=Join-Path $vs 'MSBuild/Current/Bin/amd64/MSBuild.exe'
Push-Location -LiteralPath $root
try {
    & $msbuild "$engine/WickedEngine/WickedEngine_Windows.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:WholeProgramOptimization=false /p:CL_MPCount=6 "/p:SolutionDir=$engine/" /verbosity:minimal
    if ($LASTEXITCODE) { throw 'Wicked Engine build failed.' }
    & cl.exe /nologo /std:c++17 /bigobj /Z7 /DUNICODE /D_UNICODE /MT /O2 /DNDEBUG /D_HAS_EXCEPTIONS=0 /arch:AVX /GR- /permissive- /utf-8 /LD /I"$engine/WickedEngine" src/WickedSurface.cpp /Fo:build/WickedSurface.obj /link /DEBUG /PDB:build/WorldbenchWicked.pdb /OUT:build/WorldbenchWicked.dll /IMPLIB:build/WickedSurface.lib /OPT:REF /OPT:ICF "$engine/BUILD/x64/Release/WickedEngine_Windows.lib" dxgi.lib d3d12.lib user32.lib advapi32.lib shell32.lib ole32.lib gdi32.lib ws2_32.lib winmm.lib comdlg32.lib version.lib
    if ($LASTEXITCODE) { throw 'Wicked Engine surface build failed.' }
} finally {
    Pop-Location
}
