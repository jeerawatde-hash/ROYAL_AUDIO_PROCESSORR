$ErrorActionPreference = "Stop"

Write-Host "=== ROYAL AUDIO PROCESSOR V1.3 - Windows Build ===" -ForegroundColor Cyan

foreach ($tool in @("cmake", "git")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        Write-Error "Missing required tool: $tool. Please install $tool and add it to PATH."
        exit 1
    }
}

if (-not (Test-Path "build")) {
    New-Item -ItemType Directory -Path "build" | Out-Null
}

Write-Host "[1/2] Configuring CMake (Release x64)..." -ForegroundColor Yellow
cmake -S . -B build -A x64

Write-Host "[2/2] Building ROYAL AUDIO PROCESSOR..." -ForegroundColor Yellow
cmake --build build --config Release --parallel

$exe = Get-ChildItem -Path "build" -Recurse -Filter "*.exe" |
    Where-Object { $_.FullName -match "artefacts\\Release" } |
    Select-Object -First 1

if ($exe) {
    Write-Host ""
    Write-Host "BUILD SUCCEEDED!" -ForegroundColor Green
    Write-Host "Executable: $($exe.FullName)" -ForegroundColor Green
} else {
    Write-Warning "Build finished, check build\ROYAL_AUDIO_PROCESSOR_artefacts\Release\ for the .exe file."
}
