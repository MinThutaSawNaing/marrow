param(
    [string]$Version = "2.0.0.0",
    [string]$PackageName = "",
    [string]$Publisher = "",
    [string]$PublisherDisplayName = "",
    [switch]$SkipBuild,
    [switch]$Sign,
    [string]$CertPath = "",
    [string]$CertPassword = ""
)

$ErrorActionPreference = "Stop"

$root = $PSScriptRoot
$buildDir = Join-Path $root "build"
$distDir = Join-Path $root "dist"
$stageDir = Join-Path $distDir "msix_stage"
$modelsDir = Join-Path $root "models"
$manifestTemplate = Join-Path $root "installer\AppxManifest.xml"
$msixAssetsDir = Join-Path $root "installer\Assets"

# Locate Windows SDK makeappx.exe (and signtool.exe if signing)
$sdkBinRoot = "C:\Program Files (x86)\Windows Kits\10\bin"
$makeAppx = Get-ChildItem -Path $sdkBinRoot -Recurse -Filter "makeappx.exe" -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '\\x64\\makeappx\.exe$' } |
    Sort-Object FullName -Descending |
    Select-Object -First 1 -ExpandProperty FullName

if (-not $makeAppx) {
    throw "Windows SDK makeappx.exe (x64) not found under $sdkBinRoot. Install the Windows 10/11 SDK."
}

if (-not (Test-Path $manifestTemplate)) {
    throw "AppxManifest.xml not found at $manifestTemplate"
}

foreach ($f in @("ppocrv6_medium_det.onnx", "ppocrv6_medium_rec.onnx", "ppocrv6_dict.txt")) {
    if (-not (Test-Path (Join-Path $modelsDir $f))) {
        throw "Required PP-OCRv6_medium model file missing: $modelsDir\$f"
    }
}

if (-not $SkipBuild) {
    Write-Host "[1/3] Rebuilding native C++ Qt6 + ONNX Runtime application..." -ForegroundColor Cyan
    Stop-Process -Name Marrow -Force -ErrorAction SilentlyContinue
    & powershell -ExecutionPolicy Bypass -File (Join-Path $root "build.ps1")
    if ($LASTEXITCODE -ne 0) { throw "C++ build failed" }
} else {
    Write-Host "[1/3] Skipping C++ build (-SkipBuild)..." -ForegroundColor Yellow
    if (-not (Test-Path (Join-Path $buildDir "Marrow.exe"))) {
        throw "Marrow.exe not found at $buildDir\Marrow.exe. Run without -SkipBuild first."
    }
}

Write-Host "[2/3] Preparing MSIX staging directory..." -ForegroundColor Cyan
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

# Copy PP-OCRv6_medium ONNX models + character dictionary
Copy-Item $modelsDir (Join-Path $stageDir "models") -Recurse

# Copy MSIX visual assets
Copy-Item $msixAssetsDir (Join-Path $stageDir "Assets") -Recurse

# Copy and optionally patch AppxManifest.xml
[xml]$manifest = Get-Content -Path $manifestTemplate -Raw -Encoding UTF8
$manifest.Package.Identity.Version = $Version
if ($PackageName) { $manifest.Package.Identity.Name = $PackageName }
if ($Publisher) { $manifest.Package.Identity.Publisher = $Publisher }
if ($PublisherDisplayName) { $manifest.Package.Properties.PublisherDisplayName = $PublisherDisplayName }
$stagedManifest = Join-Path $stageDir "AppxManifest.xml"
$manifest.Save($stagedManifest)

Write-Host "[3/3] Packing MSIX package..." -ForegroundColor Cyan
New-Item -ItemType Directory -Path $distDir -Force | Out-Null
$msixPath = Join-Path $distDir "Marrow_${Version}_x64.msix"
if (Test-Path $msixPath) { Remove-Item $msixPath -Force }

& $makeAppx pack /o /d $stageDir /p $msixPath
if ($LASTEXITCODE -ne 0) { throw "makeappx pack failed with exit code $LASTEXITCODE" }

if ($Sign) {
    $signTool = Get-ChildItem -Path $sdkBinRoot -Recurse -Filter "signtool.exe" -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\x64\\signtool\.exe$' } |
        Sort-Object FullName -Descending |
        Select-Object -First 1 -ExpandProperty FullName
    if (-not $signTool) {
        throw "Windows SDK signtool.exe (x64) not found under $sdkBinRoot."
    }
    if (-not $CertPath) {
        throw "When using -Sign, specify -CertPath <path-to-.pfx> (and optional -CertPassword)."
    }
    Write-Host "Signing MSIX package with $CertPath..." -ForegroundColor Cyan
    $signArgs = @("sign", "/fd", "SHA256", "/f", $CertPath)
    if ($CertPassword) { $signArgs += @("/p", $CertPassword) }
    $signArgs += $msixPath
    & $signTool @signArgs
    if ($LASTEXITCODE -ne 0) { throw "signtool failed with exit code $LASTEXITCODE" }
}

if (-not (Test-Path $msixPath)) {
    throw "MSIX package not found at $msixPath"
}

$sizeMB = [math]::Round((Get-Item $msixPath).Length / 1MB, 1)
Write-Host "MSIX READY: $msixPath ($sizeMB MB)" -ForegroundColor Green
