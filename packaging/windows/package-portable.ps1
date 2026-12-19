# Assembles the Windows portable distribution: no installer, everything
# project-local. Run from the repository root:
#   powershell -ExecutionPolicy Bypass -File packaging/windows/package-portable.ps1
param(
    [string]$BuildDir = "build/mingw-release",
    [string]$OutDir = "dist/Equilorien",
    [string]$QtDir = ".deps/Qt/6.8.3/mingw_64"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path "$BuildDir/bin/equilorien.exe")) {
    throw "equilorien.exe not found in $BuildDir/bin. Build the Release preset first."
}

if (Test-Path $OutDir) { Remove-Item -Recurse -Force $OutDir }
New-Item -ItemType Directory -Force $OutDir | Out-Null

Copy-Item "$BuildDir/bin/equilorien.exe" $OutDir
Copy-Item LICENSE, THIRD_PARTY_NOTICES.md $OutDir

$deploy = Join-Path $QtDir "bin/windeployqt.exe"
if (-not (Test-Path $deploy)) { throw "windeployqt not found at $deploy" }
& $deploy --release --no-translations --no-opengl-sw --no-system-d3d-compiler "$OutDir/equilorien.exe"
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

# Portable marker: settings, logs, cache and backups live next to the app,
# while the database location remains user-selected.
New-Item -ItemType File -Force "$OutDir/portable.flag" | Out-Null
New-Item -ItemType Directory -Force "$OutDir/Data/settings", "$OutDir/Data/logs", "$OutDir/Data/cache", "$OutDir/Data/backups" | Out-Null

Write-Output "Portable distribution assembled at $OutDir"
