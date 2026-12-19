# Builds and runs the WIC end-to-end lossless JPEG check.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$vc = @("$env:PR_VCVARS","${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat","$env:ProgramFiles\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",'H:\apps2\toolchain\msvc\setup_x64.bat') | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $vc) { throw 'MSVC not found' }
$out = Join-Path $root 'build'
$src = (@('src\tests\lossless_wic_check.cpp','src\app\codec_wic.cpp') + (Get-ChildItem (Join-Path $root 'src\core') -Filter *.cpp | ForEach-Object { 'src\core\' + $_.Name })) -join ' '
Push-Location $root
try {
  cmd /c "call `"$vc`" >nul && cl /nologo /EHsc /std:c++17 /O2 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS $src /Fo:build\ /Fe:build\lossless_wic_check.exe /link /SUBSYSTEM:CONSOLE ole32.lib windowscodecs.lib uuid.lib"
  if ($LASTEXITCODE -ne 0) { throw 'build failed' }
  # Progressive JPEG sources (WIC cannot write them): generated with Pillow when present.
  $py = @'
from PIL import Image
import random, sys
random.seed(7)
W, H = 160, 112
g = Image.new("RGB", (W, H)); c = Image.new("RGB", (W, H))
for y in range(H):
    for x in range(W):
        n = random.randrange(256); v = (x*3 + y*5 + (n >> 1)) & 255
        g.putpixel((x, y), (v, v, v)); c.putpixel((x, y), (x*255//(W-1), y*255//(H-1), n))
g.save(sys.argv[1] + "/prog_gray.jpg", progressive=True, quality=85)
c.save(sys.argv[1] + "/prog_color.jpg", progressive=True, quality=85, subsampling=2)
g.save(sys.argv[1] + "/rst_gray.jpg", quality=85, restart_marker_blocks=3)
c.save(sys.argv[1] + "/rst_color.jpg", quality=85, subsampling=2, restart_marker_blocks=5)
c.save(sys.argv[1] + "/s422_color.jpg", quality=85, subsampling=1)
c.save(sys.argv[1] + "/s444_color.jpg", quality=85, subsampling=0)
c.save(sys.argv[1] + "/prog422_color.jpg", progressive=True, quality=85, subsampling=1)
c.save(sys.argv[1] + "/prog_rst_color.jpg", progressive=True, quality=85, subsampling=2, restart_marker_blocks=4)
'@
  try { $py | python - $out 2>$null } catch {}
  & (Join-Path $out 'lossless_wic_check.exe') $out
  exit $LASTEXITCODE
} finally { Pop-Location }
