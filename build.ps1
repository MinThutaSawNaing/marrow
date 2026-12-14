$ErrorActionPreference = "Stop"

$vsVars = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
$qtRoot = "C:\Qt\6.8.0\msvc2022_64"
$buildDir = Join-Path $PSScriptRoot "build"

if (-not (Test-Path $vsVars)) {
    throw "Visual Studio 2022 vcvars64.bat not found at $vsVars"
}
if (-not (Test-Path $qtRoot)) {
    throw "Qt 6.8.0 msvc2022_64 not found at $qtRoot"
}

$tempBat = Join-Path $env:TEMP "build_marrow.bat"
@"
@echo off
call "$vsVars"
if errorlevel 1 exit /b 1
cmake -S "$PSScriptRoot" -B "$buildDir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$qtRoot"
if errorlevel 1 exit /b 1
cmake --build "$buildDir" --parallel
if errorlevel 1 exit /b 1
"$qtRoot\bin\windeployqt.exe" --release --no-translations --no-compiler-runtime "$buildDir\Marrow.exe"
if errorlevel 1 exit /b 1
"@ | Set-Content -Path $tempBat -Encoding ASCII

try {
    & cmd.exe /c "`"$tempBat`""
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed with exit code $LASTEXITCODE"
    }
} finally {
    Remove-Item $tempBat -ErrorAction SilentlyContinue
}

if (-not (Test-Path (Join-Path $buildDir "Marrow.exe"))) {
    throw "Expected binary not found at $buildDir\Marrow.exe"
}

Write-Host "Build succeeded: $buildDir\Marrow.exe" -ForegroundColor Green
