# Use a local checkout of Wicked Engine 755b51790c7d0e17032e5cf4c7f9127b91fbeb9a.
# Optional developer target. Run after scripts/build.ps1.
param(
    [Parameter(Mandatory=$true)][string]$EngineRoot,
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '../build'),
    [string]$Qsb = 'qsb.exe',
    [switch]$ReuseEngineLibrary
)
$ErrorActionPreference = 'Stop'
$engine = (Resolve-Path -LiteralPath $EngineRoot).Path
$root = Split-Path $PSScriptRoot -Parent
$outDir = (Resolve-Path -LiteralPath $BuildDirectory).Path
if (-not (Test-Path -LiteralPath "$outDir/worldbench_dx12_tests.exe")) {
    throw "Build worldbench_dx12_tests in $outDir first."
}
$library = "$engine/BUILD/x64/Release/WickedEngine_Windows.lib"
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
Push-Location -LiteralPath $outDir
try {
    if (-not $ReuseEngineLibrary) {
        & $msbuild "$engine/WickedEngine/WickedEngine_Windows.vcxproj" /p:Configuration=Release /p:Platform=x64 /p:WholeProgramOptimization=false /p:CL_MPCount=6 "/p:SolutionDir=$engine/" /verbosity:minimal
        if ($LASTEXITCODE) { throw 'Wicked Engine build failed.' }
    }
    if (-not (Test-Path -LiteralPath $library)) { throw "Wicked Engine library missing at $library" }
    # Keep the root signatures in the bytecode. The DLL needs no shader files
    # or compiler at runtime, including on an install without the Windows SDK.
    $dxc = Join-Path $env:WindowsSdkVerBinPath 'x64/dxc.exe'
    if (-not (Test-Path -LiteralPath $dxc)) { throw "Windows SDK shader compiler missing at $dxc" }
    & $Qsb --hlsl 50 -o Navigation.qsb "$root/shaders/navigation.frag"
    if ($LASTEXITCODE) { throw 'Wicked post-process generation failed.' }
    & $Qsb -x 'hlsl,50' -o Navigation.generated.hlsl Navigation.qsb
    if ($LASTEXITCODE) { throw 'Wicked post-process extraction failed.' }
    foreach ($entry in @('ComposeVS', 'ComposePS', 'NavigationVS', 'NavigationPS')) {
        $stage = $entry.Substring($entry.Length - 2)
        $shader = if ($entry.StartsWith('Navigation')) { 'wicked_navigation.hlsl' } else { 'wicked_compose.hlsl' }
        $profile = $stage.ToLowerInvariant() + '_6_0'
        & $dxc -nologo -WX -O3 -Qstrip_debug -Qstrip_reflect -I "$outDir" -T $profile -E $entry -Fh "$entry.h" -Vn "wb$entry" "$root/shaders/$shader"
        if ($LASTEXITCODE) { throw "Wicked $entry shader compilation failed." }
    }
    & cl.exe /nologo /std:c++17 /bigobj /Z7 /DUNICODE /D_UNICODE /MT /O2 /DNDEBUG /D_HAS_EXCEPTIONS=0 /arch:AVX /GR- /permissive- /utf-8 /LD /I"$outDir" /I"$engine/WickedEngine" "$root/src/WickedSurface.cpp" /Fo:WickedSurface.obj /link /DEBUG /PDB:WorldbenchWicked.pdb /OUT:WorldbenchWicked.dll /IMPLIB:WickedSurface.lib /OPT:REF /OPT:ICF $library dxgi.lib d3d12.lib user32.lib advapi32.lib shell32.lib ole32.lib gdi32.lib ws2_32.lib winmm.lib comdlg32.lib version.lib
    if ($LASTEXITCODE) { throw 'Wicked Engine surface build failed.' }
} finally {
    Pop-Location
}
