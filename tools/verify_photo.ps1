# Builds and runs the real-photo check of the Advanced photo tools.  Usage: verify_photo.ps1 <photo> <outdir>
param([Parameter(Mandatory)][string]$Photo, [Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$vc = @("$env:PR_VCVARS","${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat","$env:ProgramFiles\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",'H:\apps2\toolchain\msvc\setup_x64.bat') | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $vc) { throw 'MSVC not found' }
$src = (@('src\tests\photo_check.cpp','src\app\codec_wic.cpp') + (Get-ChildItem (Join-Path $root 'src\core') -Filter *.cpp | ForEach-Object { 'src\core\' + $_.Name })) -join ' '
Push-Location $root
try {
  New-Item -ItemType Directory -Force build\photo_obj | Out-Null
  cmd /c "call `"$vc`" >nul && cl /nologo /EHsc /std:c++17 /O2 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS $src /Fo:build\photo_obj\ /Fe:build\photo_check.exe /link /SUBSYSTEM:CONSOLE ole32.lib windowscodecs.lib uuid.lib"
  if ($LASTEXITCODE -ne 0) { throw 'build failed' }
  & build\photo_check.exe $Photo $OutDir
} finally { Pop-Location }
