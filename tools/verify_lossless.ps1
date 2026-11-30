# Builds and runs the WIC end-to-end lossless JPEG check.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$vc = @("$env:PR_VCVARS","${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat","$env:ProgramFiles\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat") | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $vc) { throw 'MSVC not found' }
$out = Join-Path $root 'build'
$src = (@('src\tests\lossless_wic_check.cpp','src\app\codec_wic.cpp') + (Get-ChildItem (Join-Path $root 'src\core') -Filter *.cpp | ForEach-Object { 'src\core\' + $_.Name })) -join ' '
Push-Location $root
try {
  cmd /c "call `"$vc`" >nul && cl /nologo /EHsc /std:c++17 /O2 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS $src /Fo:build\ /Fe:build\lossless_wic_check.exe /link /SUBSYSTEM:CONSOLE ole32.lib windowscodecs.lib uuid.lib"
  if ($LASTEXITCODE -ne 0) { throw 'build failed' }
  & (Join-Path $out 'lossless_wic_check.exe') $out
  exit $LASTEXITCODE
} finally { Pop-Location }
