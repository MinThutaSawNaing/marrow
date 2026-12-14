$ErrorActionPreference = "Stop"

$root = $PSScriptRoot
$buildDir = Join-Path $root "build"
$distDir = Join-Path $root "dist"
$stageDir = Join-Path $distDir "app"
$modelsDir = Join-Path $root "models"
$issFile = Join-Path $root "installer\Marrow.iss"

# Locate Inno Setup Compiler (ISCC.exe)
$isccCandidates = @(
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
    "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
    "C:\Program Files\Inno Setup 6\ISCC.exe"
)
$iscc = $isccCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) {
    throw "Inno Setup ISCC.exe not found."
}

foreach ($f in @("ppocrv6_medium_det.onnx", "ppocrv6_medium_rec.onnx", "ppocrv6_dict.txt")) {
    if (-not (Test-Path (Join-Path $modelsDir $f))) {
        throw "Required PP-OCRv6_medium model file missing: $modelsDir\$f"
    }
}

Write-Host "[1/3] Rebuilding native C++ Qt6 + ONNX Runtime application..." -ForegroundColor Cyan
Stop-Process -Name Marrow -Force -ErrorAction SilentlyContinue
& powershell -ExecutionPolicy Bypass -File (Join-Path $root "build.ps1")
if ($LASTEXITCODE -ne 0) { throw "C++ build failed" }

Write-Host "[2/3] Preparing standalone pure-C++ staging directory..." -ForegroundColor Cyan
if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
New-Item -ItemType Directory -Path $stageDir -Force | Out-Null

# Copy Qt6 + ONNX Runtime executable, DLLs, and Qt plugins
Copy-Item (Join-Path $buildDir "Marrow.exe") $stageDir
Copy-Item (Join-Path $buildDir "*.dll") $stageDir
foreach ($sub in @("generic", "iconengines", "imageformats", "networkinformation", "platforms", "styles", "tls")) {
    $srcSub = Join-Path $buildDir $sub
    if (Test-Path $srcSub) {
        Copy-Item $srcSub (Join-Path $stageDir $sub) -Recurse
    }
}

# Copy VC++ redistributable runtime DLLs for fresh Windows machines
foreach ($dll in @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll")) {
    $srcDll = Join-Path "C:\Windows\System32" $dll
    if (Test-Path $srcDll) {
        Copy-Item $srcDll $stageDir -Force
    }
}

# Copy PP-OCRv6_medium ONNX models + character dictionary (zero Python runtime!)
Copy-Item $modelsDir (Join-Path $stageDir "models") -Recurse

Write-Host "[3/3] Compiling Inno Setup installer..." -ForegroundColor Cyan
& $iscc $issFile
if ($LASTEXITCODE -ne 0) { throw "Inno Setup compilation failed" }

$installer = Join-Path $distDir "Marrow_Setup_2.0.0.exe"
if (-not (Test-Path $installer)) {
    throw "Installer not found at $installer"
}

$sizeMB = [math]::Round((Get-Item $installer).Length / 1MB, 1)
Write-Host "INSTALLER READY: $installer ($sizeMB MB)" -ForegroundColor Green
