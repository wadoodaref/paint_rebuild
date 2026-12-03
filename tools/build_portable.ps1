# Build a portable PaintRebuild folder + zip (no installer, no registry setup).
# Usage: powershell -ExecutionPolicy Bypass -File tools\build_portable.ps1
param([string]$ToolchainBin = '')

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$build = Join-Path $root 'build'
$exe = Join-Path $build 'paintrebuild.exe'
# Rules v8: portable output goes to the main projects folder's 1output,
# resolved from this project's location (no hardcoded drive letter).
$mainProjects = Split-Path -Parent $root
$outputRoot = if ($env:PR_OUTPUT_ROOT) { $env:PR_OUTPUT_ROOT } else { Join-Path $mainProjects '1output' }
$projectName = Split-Path -Leaf $root
$app = Join-Path $outputRoot $projectName

if (-not (Test-Path -LiteralPath $exe)) {
    Write-Host 'build output missing; running build.ps1 ...'
    & (Join-Path $root 'build.ps1')
}
if (-not (Test-Path -LiteralPath $exe)) { throw "missing $exe" }

if (-not $ToolchainBin) {
    $candidates = @(
        'G:\PROJECTS\.toolchain\winlibs-mingw64\bin',
        'G:\PROJECTS\.toolchain\mingw64\bin',
        "$env:USERPROFILE\.toolchain\winlibs-mingw64\bin"
    )
    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath (Join-Path $c 'libwinpthread-1.dll')) { $ToolchainBin = $c; break }
    }
}

New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
if (Test-Path -LiteralPath $app) { Remove-Item -LiteralPath $app -Recurse -Force }
New-Item -ItemType Directory -Force -Path (Join-Path $app 'assets\icons') | Out-Null

Copy-Item -LiteralPath $exe -Destination (Join-Path $app 'PaintRebuild.exe')
Copy-Item -Path (Join-Path $root 'assets\icons\*.png') -Destination (Join-Path $app 'assets\icons') -Force

# MinGW builds need the pthread runtime beside the exe; MSVC builds do not.
if ($ToolchainBin -and (Test-Path -LiteralPath (Join-Path $ToolchainBin 'libwinpthread-1.dll'))) {
    Copy-Item -LiteralPath (Join-Path $ToolchainBin 'libwinpthread-1.dll') -Destination $app -Force
}

$readme = @'
PaintRebuild — portable Win32/C++17 rebuild of the Microsoft Paint workflow.

Run PaintRebuild.exe directly. No installation, registry setup or build tools
are required. Keep the assets folder next to the executable; the shell loads
its Paint-derived icons from assets\icons at startup.

Requires 64-bit Windows 10 or newer (Universal CRT is part of the OS).
Icons are rendered from the read-only Paint 11 SVG references in the source
repository plus genuine glyphs extracted from the installed MS Paint package.
Cloud/AI/provenance/telemetry modules from the original are not included.

Autorecovery snapshots and settings are stored per user under
%LOCALAPPDATA%\PaintRebuild (this is intentionally not portable).
'@
Set-Content -LiteralPath (Join-Path $app 'README.txt') -Value $readme -Encoding UTF8

$zip = Join-Path $outputRoot "$projectName.zip"
# Compress-Archive has hung here leaving a 0-byte zip; the .NET writer takes about a second.
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
[IO.Compression.ZipFile]::CreateFromDirectory($app, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)

$iconCount = (Get-ChildItem -LiteralPath (Join-Path $app 'assets\icons') -Filter *.png | Measure-Object).Count
$zipSize = (Get-Item -LiteralPath $zip).Length
"portable: $app"
"zip: $zip ($zipSize bytes, $iconCount icons)"
