<# 
.SYNOPSIS
    AudioVisualizerRT-Review Deployment Script
    Creates a portable distribution package with all dependencies

.DESCRIPTION
    This script builds the project in Release mode and packages it with all 
    required runtime dependencies into a standalone distribution folder.

.PARAMETER OutputDir
    The directory where the deployment package will be created.
    Default: .\deploy

.PARAMETER NoBuild
    Skip the build step (use existing Release build)

.PARAMETER CreateZip
    Create a ZIP archive of the deployment package

.EXAMPLE
    .\deploy.ps1
    Creates deployment package in .\deploy

.EXAMPLE
    .\deploy.ps1 -OutputDir "C:\Releases\v1.0" -CreateZip
    Creates deployment package and ZIP in specified directory
#>

param(
    [string]$OutputDir = ".\deploy",
    [switch]$NoBuild,
    [switch]$CreateZip
)

$ErrorActionPreference = "Stop"

# Configuration
$ProjectName = "AudioVisualizerRT-Review"
$ProjectRoot = $PSScriptRoot
$BuildDir = Join-Path $ProjectRoot "build"
$ReleaseBin = Join-Path $BuildDir "Release"

# CUDA paths (try multiple versions)
$CudaPaths = @(
    "C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.0",
    "C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.4",
    "C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.0"
)

# Find CUDA installation
$CudaPath = $null
foreach ($path in $CudaPaths) {
    if (Test-Path $path) {
        $CudaPath = $path
        Write-Host "Found CUDA at: $CudaPath" -ForegroundColor Green
        break
    }
}

if (-not $CudaPath) {
    Write-Warning "CUDA installation not found. CUDA DLLs will need to be added manually."
}

# Create output directory
if (-not (Test-Path $OutputDir)) {
    New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
}
$OutputDir = Resolve-Path $OutputDir
$DeployDir = Join-Path $OutputDir $ProjectName

if (Test-Path $DeployDir) {
    Write-Host "Removing existing deployment directory..." -ForegroundColor Yellow
    Remove-Item -Recurse -Force $DeployDir
}
New-Item -ItemType Directory -Path $DeployDir -Force | Out-Null

Write-Host "`n========================================" -ForegroundColor Cyan
Write-Host " AudioVisualizerRT-Review Deployment" -ForegroundColor Cyan
Write-Host "========================================`n" -ForegroundColor Cyan

# Step 1: Build if needed
if (-not $NoBuild) {
    Write-Host "[1/5] Building Release configuration..." -ForegroundColor Cyan
    
    Push-Location $BuildDir
    try {
        cmake --build . --config Release
        if ($LASTEXITCODE -ne 0) {
            throw "Build failed with exit code $LASTEXITCODE"
        }
    }
    finally {
        Pop-Location
    }
    Write-Host "Build completed successfully" -ForegroundColor Green
} else {
    Write-Host "[1/5] Skipping build (using existing Release)" -ForegroundColor Yellow
}

# Verify executable exists
$ExePath = Join-Path $ReleaseBin "$ProjectName.exe"
if (-not (Test-Path $ExePath)) {
    throw "Executable not found at: $ExePath"
}

# Step 2: Copy main executable
Write-Host "[2/5] Copying application files..." -ForegroundColor Cyan

Copy-Item $ExePath $DeployDir
Write-Host "  Copied: $ProjectName.exe"

# Step 3: Copy CUDA runtime DLLs
Write-Host "[3/5] Copying CUDA dependencies..." -ForegroundColor Cyan

if ($CudaPath) {
    $CudaBin = Join-Path $CudaPath "bin"
    $CudaDlls = @(
        "cudart64_*.dll",     # CUDA runtime
        "cufft64_*.dll",      # cuFFT library
        "cublas64_*.dll",     # cuBLAS (if needed)
        "cublasLt64_*.dll"    # cuBLAS Lt (if needed)
    )
    
    $CopiedDlls = @()
    foreach ($pattern in $CudaDlls) {
        $dlls = Get-ChildItem -Path $CudaBin -Filter $pattern -ErrorAction SilentlyContinue
        foreach ($dll in $dlls) {
            Copy-Item $dll.FullName $DeployDir
            Write-Host "  Copied: $($dll.Name)"
            $CopiedDlls += $dll.Name
        }
    }
    
    if ($CopiedDlls.Count -eq 0) {
        Write-Warning "No CUDA DLLs found. Users will need CUDA Toolkit installed."
    }
} else {
    Write-Warning "CUDA path not found. Skipping CUDA DLL copy."
}

# Step 4: Copy Spout dependencies from deps folder
Write-Host "[4/5] Copying Spout dependencies..." -ForegroundColor Cyan

$SpoutSearchPaths = @(
    (Join-Path $ProjectRoot "deps\SpoutSDK"),
    (Join-Path $ProjectRoot "deps\Spout\Binaries\x64"),
    (Join-Path $ProjectRoot "deps\Spout2\BUILD\Binaries\x64"),
    (Join-Path $ProjectRoot "SpoutSDK\Binaries\x64")
)

$SpoutFound = $false
foreach ($path in $SpoutSearchPaths) {
    if (Test-Path $path) {
        $spoutDlls = Get-ChildItem -Path $path -Filter "*.dll" -ErrorAction SilentlyContinue
        foreach ($dll in $spoutDlls) {
            Copy-Item $dll.FullName $DeployDir
            Write-Host "  Copied: $($dll.Name)"
            $SpoutFound = $true
        }
        if ($SpoutFound) { break }
    }
}

# Also copy GLFW if statically linked DLL is used
$GlfwPath = Join-Path $ProjectRoot "deps\glfw\lib-vc2022\glfw3.dll"
if (Test-Path $GlfwPath) {
    Copy-Item $GlfwPath $DeployDir
    Write-Host "  Copied: glfw3.dll"
}

if (-not $SpoutFound) {
    Write-Warning "Spout DLLs not found. Users will need Spout installed separately."
}

# Step 5: Create documentation and config files
Write-Host "[5/5] Creating deployment documentation..." -ForegroundColor Cyan

# Create README for deployment
$DeployReadme = @"
# AudioVisualizerRT-Review - Portable Distribution

## Quick Start

1. Ensure your system meets requirements:
   - Windows 10/11 64-bit
   - NVIDIA GPU with CUDA support (GTX 1060 or better recommended)
   - NVIDIA drivers version 535+ (for CUDA 12.x)
   - If CUDA DLLs are not included, install CUDA Toolkit 12.x

2. Run the application:
   ```
   AudioVisualizerRT-Review.exe
   ```

3. For headless/testing mode:
   ```
   AudioVisualizerRT-Review.exe --help
   ```

## Command-Line Options

| Option | Description |
|--------|-------------|
| ``--help`` | Show all available options |
| ``--bypass-all`` | Internal loopback (skip Spout) |
| ``--bypass-spout`` | Spout self-loopback (skip TouchDesigner) |
| ``--headless`` | No GUI mode (for automated testing) |
| ``--duration <sec>`` | Auto-exit after N seconds |
| ``--log <file.csv>`` | Log metrics to CSV file |
| ``--json`` | Output JSON status on exit |

## TouchDesigner Integration

1. Create Spout In TOP:
   - Sender Name: ``AudioVisualizerRT-Review``
   - Pixel Format: 32-bit float (RGBA)

2. Create Spout Out TOP:
   - Sender Name: ``AudioVisualizerRT-Review_Return``
   - Pixel Format: 32-bit float (RGBA)

**Important**: Do NOT use HSV to RGB or RGB to HSV TOPs in the audio path!

## Troubleshooting

| Issue | Solution |
|-------|----------|
| "cudart64_*.dll not found" | Install CUDA Toolkit or copy DLLs from CUDA bin folder |
| No Spout connection | Check sender name matches exactly |
| Application crashes | Run with ``--bypass-all`` to test internal codec |
| Audio stuttering | Check WASAPI status in GUI; reduce buffer if needed |

## Files Included

- ``AudioVisualizerRT-Review.exe`` - Main application
- CUDA runtime DLLs (if packaged)
- Spout DLLs (if packaged)
- This README

## Building from Source

See the main project README.md and PROFESSIONAL_MANUAL.md for build instructions.

## Version Information

Package created: $(Get-Date -Format "yyyy-MM-dd HH:mm:ss")
"@

Set-Content -Path (Join-Path $DeployDir "README.md") -Value $DeployReadme
Write-Host "  Created: README.md"

# Create a simple batch launcher
$LauncherBat = @"
@echo off
cd /d "%~dp0"
AudioVisualizerRT-Review.exe %*
if %ERRORLEVEL% neq 0 pause
"@

Set-Content -Path (Join-Path $DeployDir "run.bat") -Value $LauncherBat
Write-Host "  Created: run.bat"

# Create bypass test batch files
$BypassAllBat = @"
@echo off
cd /d "%~dp0"
echo Running internal bypass test (no Spout)...
AudioVisualizerRT-Review.exe --bypass-all
pause
"@

Set-Content -Path (Join-Path $DeployDir "test_bypass_all.bat") -Value $BypassAllBat
Write-Host "  Created: test_bypass_all.bat"

$BypassSpoutBat = @"
@echo off
cd /d "%~dp0"
echo Running Spout loopback test (no TouchDesigner)...
AudioVisualizerRT-Review.exe --bypass-spout
pause
"@

Set-Content -Path (Join-Path $DeployDir "test_bypass_spout.bat") -Value $BypassSpoutBat
Write-Host "  Created: test_bypass_spout.bat"

# Create ZIP if requested
if ($CreateZip) {
    Write-Host "`nCreating ZIP archive..." -ForegroundColor Cyan
    $ZipPath = Join-Path $OutputDir "$ProjectName-portable.zip"
    
    if (Test-Path $ZipPath) {
        Remove-Item $ZipPath -Force
    }
    
    Compress-Archive -Path $DeployDir -DestinationPath $ZipPath
    Write-Host "Created: $ZipPath" -ForegroundColor Green
}

# Summary
Write-Host "`n========================================" -ForegroundColor Cyan
Write-Host " Deployment Complete!" -ForegroundColor Green
Write-Host "========================================" -ForegroundColor Cyan

$DeployedFiles = Get-ChildItem $DeployDir
Write-Host "`nDeployment directory: $DeployDir"
Write-Host "Files packaged: $($DeployedFiles.Count)"
Write-Host ""

foreach ($file in $DeployedFiles) {
    $size = if ($file.Length -gt 1MB) { 
        "{0:N1} MB" -f ($file.Length / 1MB)
    } else {
        "{0:N0} KB" -f ($file.Length / 1KB)
    }
    Write-Host ("  {0,-40} {1,10}" -f $file.Name, $size)
}

$TotalSize = ($DeployedFiles | Measure-Object -Property Length -Sum).Sum
Write-Host ("-" * 52)
Write-Host ("  {0,-40} {1,10}" -f "Total:", ("{0:N1} MB" -f ($TotalSize / 1MB)))

Write-Host "`nTo test the deployment:" -ForegroundColor Yellow
Write-Host "  cd `"$DeployDir`""
Write-Host "  .\run.bat"
