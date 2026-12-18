# Build PaintRebuild (native Win32). Locates the C++ toolchain itself.
param(
    [switch]$Clean,
    [switch]$Verbose,
    [string[]]$Only = @()   # selftest, app (app appears in Stage 6)
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $root 'build'

function Find-VcVars {
    $candidates = @(
        "$env:PR_VCVARS",
        "$env:ProgramFiles\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
        "$env:ProgramFiles\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
        "$env:ProgramFiles\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
        "$env:ProgramFiles\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
        'H:\apps2\toolchain\msvc\setup_x64.bat',
        'H:\apps2\toolchain\msvc\VC\Auxiliary\Build\vcvars64.bat'
    )
    foreach ($c in $candidates) { if ($c -and (Test-Path $c)) { return $c } }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $install = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
        if ($install) {
            $p = Join-Path $install 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path $p) { return $p }
        }
    }
    return $null
}

function Find-MingwGxx {
    $candidates = @(
        "$env:PR_MINGW_GXX",
        'G:\PROJECTS\.toolchain\winlibs-mingw64\bin\g++.exe',
        'G:\PROJECTS\.toolchain\mingw64\bin\g++.exe',
        "$env:USERPROFILE\.toolchain\winlibs-mingw64\bin\g++.exe",
        'C:\mingw64\bin\g++.exe',
        'C:\msys64\mingw64\bin\g++.exe'
    )
    foreach ($c in $candidates) { if ($c -and (Test-Path $c)) { return $c } }
    $inPath = Get-Command g++ -ErrorAction SilentlyContinue
    if ($inPath) { return $inPath.Source }
    return $null
}

$vcvars = Find-VcVars
$mingw = $null
if (-not $vcvars) { $mingw = Find-MingwGxx }
if (-not $vcvars -and -not $mingw) {
    throw 'No C++ toolchain found. Install VS Build Tools (C++ workload) or extract portable MinGW-w64 and set PR_MINGW_GXX to its g++.exe.'
}
if ($Verbose) { Write-Host "toolchain: $(if ($vcvars) { $vcvars } else { $mingw })" }

if ($Clean -and (Test-Path $build)) { Remove-Item $build -Recurse -Force }
New-Item -ItemType Directory -Force -Path $build | Out-Null

$coreSrc = @(Get-ChildItem -Path (Join-Path $root 'src\core') -Filter '*.cpp' -ErrorAction SilentlyContinue |
             ForEach-Object { '..\src\core\' + $_.Name })
$toolSrc = @(Get-ChildItem -Path (Join-Path $root 'src\tools') -Filter '*.cpp' -ErrorAction SilentlyContinue |
             ForEach-Object { '..\src\tools\' + $_.Name })
$testSrc = @('..\src\tests\selftest.cpp')
$appSrc = @(Get-ChildItem -Path (Join-Path $root 'src\app') -Filter '*.cpp' -ErrorAction SilentlyContinue |
            ForEach-Object { '..\src\app\' + $_.Name })
$want = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

function Build-Step([string]$key, [string]$name, [string]$cmd) {
    if ($want.Count -gt 0 -and $want -notcontains $key) { return }
    Write-Host "building $name ..."
    if ($vcvars) { cmd /c $cmd } else { Invoke-Expression $cmd }
    if ($LASTEXITCODE -ne 0) { throw "$name build failed ($LASTEXITCODE)" }
}

Push-Location $build
try {
    if ($vcvars) {
        $common = '/nologo /utf-8 /EHsc /std:c++17 /W3 /O2 /DUNICODE /D_UNICODE /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS'
        $src = ($testSrc + $coreSrc + $toolSrc) -join ' '
        Build-Step 'selftest' 'pr_selftest.exe' "call `"$vcvars`" >nul && cl $common $src /Fe:pr_selftest.exe /link /SUBSYSTEM:CONSOLE"
        $appAll = ($appSrc + $coreSrc + $toolSrc) -join ' '
        Build-Step 'app' 'paintrebuild.exe' "call `"$vcvars`" >nul && cl $common $appAll /Fe:paintrebuild.exe /link /MANIFEST:EMBED /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib comdlg32.lib shell32.lib ole32.lib advapi32.lib windowscodecs.lib msimg32.lib uuid.lib gdiplus.lib windowsapp.lib mfplat.lib mfreadwrite.lib mfuuid.lib mf.lib"
        Build-Step 'app' 'launcher.exe' "call `"$vcvars`" >nul && cl $common ..\tools\launcher.cpp /Fe:launcher.exe /link /SUBSYSTEM:WINDOWS user32.lib"
        # Sample plugin (plugins\pr_plugin.h) so the plugin host has something to load.
        New-Item -ItemType Directory -Force -Path (Join-Path $build 'plugins') | Out-Null
        Build-Step 'app' 'plugins\sample_grey.dll' "call `"$vcvars`" >nul && cl $common /LD ..\plugins\sample_grey.cpp /Fe:plugins\sample_grey.dll"
        # src/core as a static library (no Win32, no UI): what the FastStone rebuild can link.
        # Opt-in (-Only corelib) so the normal build loop stays fast.
        if ($want -contains 'corelib') {
            New-Item -ItemType Directory -Force -Path (Join-Path $build 'core_lib') | Out-Null
            $coreJoin = $coreSrc -join ' '
            Build-Step 'corelib' 'pr_core.lib' "call `"$vcvars`" >nul && cl $common /c $coreJoin /Fo:core_lib\ && lib /nologo /OUT:pr_core.lib core_lib\*.obj"
        }
    } else {
        $common = '-std=c++17 -O2 -Wall -DUNICODE -D_UNICODE -DNOMINMAX -D_WIN32_WINNT=0x0602 -DWINVER=0x0602 -static'
        $src = ($testSrc + $coreSrc + $toolSrc) -join ' '
        Build-Step 'selftest' 'pr_selftest.exe' "& `"$mingw`" $common $src -o pr_selftest.exe"
        $appAll = ($appSrc + $coreSrc + $toolSrc) -join ' '
        Build-Step 'app' 'paintrebuild.exe' "& `"$mingw`" $common -municode $appAll -o paintrebuild.exe -mwindows -luser32 -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -lole32 -ladvapi32 -lwindowscodecs -lmsimg32 -luuid -lgdiplus -lmfplat -lmfreadwrite -lmfuuid -lmf"
        Build-Step 'app' 'launcher.exe' "& `"$mingw`" $common -municode ..\tools\launcher.cpp -o launcher.exe -mwindows -luser32"
        New-Item -ItemType Directory -Force -Path (Join-Path $build 'plugins') | Out-Null
        Build-Step 'app' 'plugins\sample_grey.dll' "& `"$mingw`" $common -shared ..\plugins\sample_grey.cpp -o plugins\sample_grey.dll"
        if ($want -contains 'corelib') {
            New-Item -ItemType Directory -Force -Path (Join-Path $build 'core_lib') | Out-Null
            $coreJoin = $coreSrc -join ' '
            Build-Step 'corelib' 'libpr_core.a' "& `"$mingw`" $common -c $coreJoin && ar rcs libpr_core.a (Get-ChildItem -Filter '*.o' | ForEach-Object { `$_.Name })"
        }
    }
} finally {
    Pop-Location
}

# The Win32 shell loads icons from <exe dir>\assets\icons; stage them next to
# the executable so a clean checkout can run straight from build\.
$iconDest = Join-Path $build 'assets\icons'
New-Item -ItemType Directory -Force -Path $iconDest | Out-Null
Copy-Item -Path (Join-Path $root 'assets\icons\*.png') -Destination $iconDest -Force

Write-Host "build OK -> $build"
