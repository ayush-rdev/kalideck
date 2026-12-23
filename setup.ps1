# setup.ps1 - one-command installer & builder for Kali Deck on Windows.
# Usage: pwsh -ExecutionPolicy Bypass -File .\setup.ps1
$ErrorActionPreference = "Stop"

$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$DeckDir = Join-Path $Here "kali-deck"
$BuildDir = Join-Path $Here "build"

Write-Host "==> Checking Windows build tools" -ForegroundColor Cyan

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
  Write-Host "    Installing CMake via winget..."
  winget install --id Kitware.CMake -e --accept-source-agreements --accept-package-agreements
}

if (Get-Command node -ErrorAction SilentlyContinue) {
  Write-Host "==> Building embedded web UI" -ForegroundColor Cyan
  Push-Location $DeckDir
  if (-not (Test-Path "node_modules")) { npm install --no-audit --no-fund }
  npm run build
  Pop-Location
} else {
  Write-Warning "node not found; building without regenerating embedded UI assets"
}

Write-Host "==> Compiling kalideck (C++20 with ConPTY)" -ForegroundColor Cyan
cmake -B $BuildDir -S $Here -DCMAKE_BUILD_TYPE=Release
cmake --build $BuildDir --config Release --parallel

$Exe = Join-Path $BuildDir "Release\kalideck.exe"
if (-not (Test-Path $Exe)) { $Exe = Join-Path $BuildDir "kalideck.exe" }
if (-not (Test-Path $Exe)) { throw "Build finished but kalideck.exe was not found" }

Write-Host "==> Running self-test" -ForegroundColor Cyan
& $Exe self-test

$InstallDir = Join-Path $env:LOCALAPPDATA "kalideck\bin"
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
Copy-Item -Force $Exe (Join-Path $InstallDir "kalideck.exe")

Write-Host "`n==> Installed to $InstallDir\kalideck.exe" -ForegroundColor Green
Write-Host "    Start:    `"$InstallDir\kalideck.exe`" serve"
Write-Host "    Doctor:   `"$InstallDir\kalideck.exe`" doctor"
Write-Host "    Password: `"$InstallDir\kalideck.exe`" password show"
