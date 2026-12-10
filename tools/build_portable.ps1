# Build a portable PaintRebuild folder + zip (no installer, no registry setup).
# Usage: powershell -ExecutionPolicy Bypass -File tools\build_portable.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$build = Join-Path $root 'build'
$exe = Join-Path $build 'paintrebuild.exe'
# Rules v8: portable output goes to the main projects folder's 1output,
# resolved from this project's location (no hardcoded drive letter). Projects
# may sit in category subfolders, so walk up to the folder that owns 1output
# (or carries the shared rules file) instead of assuming the direct parent.
$mainProjects = Split-Path -Parent $root
$candidate = $mainProjects
while ($candidate) {
    if ((Test-Path -LiteralPath (Join-Path $candidate '1output')) -or
        (Test-Path -LiteralPath (Join-Path $candidate 'general_rules_read_first_v8.md'))) {
        $mainProjects = $candidate   # keep the highest match: the main projects folder
    }
    $up = Split-Path -Parent $candidate
    if ($up -eq $candidate -or -not $up) { break }
    $candidate = $up
}
$outputRoot = if ($env:PR_OUTPUT_ROOT) { $env:PR_OUTPUT_ROOT } else { Join-Path $mainProjects '1output' }
$projectName = Split-Path -Leaf $root
$app = Join-Path $outputRoot $projectName

if (-not (Test-Path -LiteralPath $exe)) {
    Write-Host 'build output missing; running build.ps1 ...'
    & (Join-Path $root 'build.ps1')
}
if (-not (Test-Path -LiteralPath $exe)) { throw "missing $exe" }

New-Item -ItemType Directory -Force -Path $outputRoot | Out-Null
if (Test-Path -LiteralPath $app) { Remove-Item -LiteralPath $app -Recurse -Force }
# Only the launcher sits in the root; the program and its files live in app\.
$inner = Join-Path $app 'app'
New-Item -ItemType Directory -Force -Path (Join-Path $inner 'assets\icons') | Out-Null

Copy-Item -LiteralPath (Join-Path $build 'launcher.exe') -Destination (Join-Path $app 'PaintRebuild.exe')
Copy-Item -LiteralPath $exe -Destination (Join-Path $inner 'PaintRebuild.exe')
Copy-Item -Path (Join-Path $root 'assets\icons\*.png') -Destination (Join-Path $inner 'assets\icons') -Force
# Plugin DLLs sit next to the program (the host scans <exe dir>\plugins).
if (Test-Path -LiteralPath (Join-Path $build 'plugins')) {
    $pluginDest = Join-Path $inner 'plugins'
    New-Item -ItemType Directory -Force -Path $pluginDest | Out-Null
    Copy-Item -Path (Join-Path $build 'plugins\*') -Destination $pluginDest -Force
}

$readme = @'
PaintRebuild — portable Win32/C++17 rebuild of the Microsoft Paint workflow.

Run PaintRebuild.exe in the folder above. No installation, registry setup or build tools
are required. Keep the app folder next to that file; the program loads its
Paint-derived icons from app\assets\icons at startup.

Requires 64-bit Windows 10 or newer (Universal CRT is part of the OS).
Icons are rendered from the read-only Paint 11 SVG references in the source
repository plus genuine glyphs extracted from the installed MS Paint package.
Cloud/AI/provenance/telemetry modules from the original are not included.

Autorecovery snapshots and settings are stored per user under
%LOCALAPPDATA%\PaintRebuild (this is intentionally not portable).
'@
Set-Content -LiteralPath (Join-Path $inner 'README.txt') -Value $readme -Encoding UTF8

$zip = Join-Path $outputRoot "$projectName.zip"
# Compress-Archive has hung here leaving a 0-byte zip; the .NET writer takes about a second.
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
[IO.Compression.ZipFile]::CreateFromDirectory($app, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)

$iconCount = (Get-ChildItem -LiteralPath (Join-Path $inner 'assets\icons') -Filter *.png | Measure-Object).Count
$zipSize = (Get-Item -LiteralPath $zip).Length
"portable: $app"
"zip: $zip ($zipSize bytes, $iconCount icons)"
