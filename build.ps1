$ErrorActionPreference = "Stop"

$vsVarsCandidates = @(
    "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
    "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
)
$vsVars = $vsVarsCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $vsVars) {
    $vswhere = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsPaths = & $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        foreach ($p in $vsPaths) {
            $cand = Join-Path $p "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path $cand) { $vsVars = $cand; break }
        }
    }
}

$qtRoot = Get-ChildItem -Path "C:\Qt" -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^6\.' } |
    Sort-Object Name -Descending |
    ForEach-Object { Join-Path $_.FullName "msvc2022_64" } |
    Where-Object { Test-Path $_ } |
    Select-Object -First 1

$buildDir = Join-Path $PSScriptRoot "build"

if (-not $vsVars) {
    throw "Visual Studio vcvars64.bat not found."
}
if (-not $qtRoot) {
    throw "Qt 6 msvc2022_64 not found under C:\Qt"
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
