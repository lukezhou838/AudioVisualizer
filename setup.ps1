# Audio Visualizer VST Plugin - Setup Script
# This script helps set up the build environment

param(
    [switch]$DownloadJuce,
    [switch]$DownloadSpout,
    [switch]$Build
)

$ProjectRoot = $PSScriptRoot

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Audio Visualizer VST - Setup" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""

# Check for JUCE
$JucePath = Join-Path $ProjectRoot "JUCE"
if (-not (Test-Path $JucePath)) {
    Write-Host "[!] JUCE not found at $JucePath" -ForegroundColor Yellow
    
    if ($DownloadJuce) {
        Write-Host "    Downloading JUCE..." -ForegroundColor Gray
        git clone --depth 1 --branch master https://github.com/juce-framework/JUCE.git $JucePath
        if ($LASTEXITCODE -eq 0) {
            Write-Host "    [OK] JUCE downloaded" -ForegroundColor Green
        } else {
            Write-Host "    [FAIL] Failed to download JUCE" -ForegroundColor Red
        }
    } else {
        Write-Host "    Run with -DownloadJuce to download automatically" -ForegroundColor Gray
        Write-Host "    Or clone manually: git clone https://github.com/juce-framework/JUCE.git JUCE" -ForegroundColor Gray
    }
} else {
    Write-Host "[OK] JUCE found at $JucePath" -ForegroundColor Green
}

# Check for Spout SDK
$SpoutPath = Join-Path $ProjectRoot "SpoutSDK"
if (-not (Test-Path $SpoutPath)) {
    Write-Host "[!] Spout SDK not found at $SpoutPath" -ForegroundColor Yellow
    
    if ($DownloadSpout) {
        Write-Host "    Downloading Spout SDK..." -ForegroundColor Gray
        
        # Create directory structure
        New-Item -ItemType Directory -Force -Path (Join-Path $SpoutPath "include") | Out-Null
        New-Item -ItemType Directory -Force -Path (Join-Path $SpoutPath "lib") | Out-Null
        New-Item -ItemType Directory -Force -Path (Join-Path $SpoutPath "bin") | Out-Null
        
        # Download from Spout releases
        $SpoutUrl = "https://github.com/leadedge/Spout2/releases/download/2.007h/SpoutSDK.zip"
        $SpoutZip = Join-Path $env:TEMP "SpoutSDK.zip"
        
        try {
            Invoke-WebRequest -Uri $SpoutUrl -OutFile $SpoutZip
            Expand-Archive -Path $SpoutZip -DestinationPath $env:TEMP -Force
            
            # Copy files to our SDK directory
            $ExtractedPath = Join-Path $env:TEMP "SpoutSDK"
            if (Test-Path $ExtractedPath) {
                Copy-Item -Path "$ExtractedPath\*" -Destination $SpoutPath -Recurse -Force
                Write-Host "    [OK] Spout SDK downloaded" -ForegroundColor Green
            }
            
            Remove-Item $SpoutZip -Force -ErrorAction SilentlyContinue
        } catch {
            Write-Host "    [FAIL] Failed to download Spout SDK: $_" -ForegroundColor Red
            Write-Host "    Please download manually from: https://github.com/leadedge/Spout2/releases" -ForegroundColor Gray
        }
    } else {
        Write-Host "    Run with -DownloadSpout to download automatically" -ForegroundColor Gray
        Write-Host "    Or download from: https://github.com/leadedge/Spout2/releases" -ForegroundColor Gray
    }
} else {
    Write-Host "[OK] Spout SDK found at $SpoutPath" -ForegroundColor Green
}

Write-Host ""

# Build
if ($Build) {
    Write-Host "Building plugin..." -ForegroundColor Cyan
    
    $BuildDir = Join-Path $ProjectRoot "build"
    if (-not (Test-Path $BuildDir)) {
        New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
    }
    
    Push-Location $BuildDir
    
    # Configure
    Write-Host "  Configuring CMake..." -ForegroundColor Gray
    cmake .. -G "Visual Studio 17 2022" -A x64
    
    if ($LASTEXITCODE -eq 0) {
        # Build
        Write-Host "  Building Release..." -ForegroundColor Gray
        cmake --build . --config Release
        
        if ($LASTEXITCODE -eq 0) {
            Write-Host "[OK] Build successful!" -ForegroundColor Green
            
            # Show output location
            $VstPath = Join-Path $BuildDir "AudioVisualizerVST_artefacts\Release\VST3\Audio Visualizer.vst3"
            if (Test-Path $VstPath) {
                Write-Host "    VST3: $VstPath" -ForegroundColor Gray
            }
        } else {
            Write-Host "[FAIL] Build failed" -ForegroundColor Red
        }
    } else {
        Write-Host "[FAIL] CMake configuration failed" -ForegroundColor Red
    }
    
    Pop-Location
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Setup Complete" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "Next steps:" -ForegroundColor Yellow
Write-Host "  1. Ensure JUCE and Spout SDK are in place" -ForegroundColor Gray
Write-Host "  2. Run: .\setup.ps1 -Build" -ForegroundColor Gray
Write-Host "  3. Copy VST3 to your DAW's plugin folder" -ForegroundColor Gray
Write-Host ""
