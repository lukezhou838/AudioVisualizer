# AVA 10.3 Setup Script
# Downloads dependencies and builds the project

param(
    [switch]$DownloadAll,
    [switch]$Build,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$ProjectRoot = $PSScriptRoot

Write-Host "AVA 10.3 Setup" -ForegroundColor Cyan
Write-Host "=============`n" -ForegroundColor Cyan

# Create deps directory
$DepsDir = Join-Path $ProjectRoot "deps"
if (!(Test-Path $DepsDir)) {
    New-Item -ItemType Directory -Path $DepsDir | Out-Null
}

# Download GLFW
$GlfwDir = Join-Path $DepsDir "glfw"
if (!(Test-Path $GlfwDir)) {
    Write-Host "Downloading GLFW..." -ForegroundColor Yellow
    $GlfwUrl = "https://github.com/glfw/glfw/releases/download/3.3.9/glfw-3.3.9.bin.WIN64.zip"
    $GlfwZip = Join-Path $DepsDir "glfw.zip"
    
    Invoke-WebRequest -Uri $GlfwUrl -OutFile $GlfwZip
    Expand-Archive -Path $GlfwZip -DestinationPath $DepsDir -Force
    Rename-Item (Join-Path $DepsDir "glfw-3.3.9.bin.WIN64") $GlfwDir
    Remove-Item $GlfwZip
    
    # Reorganize GLFW structure
    Move-Item (Join-Path $GlfwDir "include") (Join-Path $GlfwDir "include_temp")
    New-Item -ItemType Directory -Path (Join-Path $GlfwDir "include") | Out-Null
    Move-Item (Join-Path $GlfwDir "include_temp\GLFW") (Join-Path $GlfwDir "include\GLFW")
    Remove-Item (Join-Path $GlfwDir "include_temp")
    
    New-Item -ItemType Directory -Path (Join-Path $GlfwDir "lib") | Out-Null
    Copy-Item (Join-Path $GlfwDir "lib-vc2022\glfw3.lib") (Join-Path $GlfwDir "lib\glfw3.lib")
    
    Write-Host "GLFW downloaded and extracted" -ForegroundColor Green
}

# Download/Create GLAD
$GladDir = Join-Path $DepsDir "glad"
if (!(Test-Path $GladDir)) {
    Write-Host "Creating GLAD loader..." -ForegroundColor Yellow
    New-Item -ItemType Directory -Path $GladDir | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $GladDir "include\glad") | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $GladDir "include\KHR") | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $GladDir "src") | Out-Null
    
    # We'll create minimal glad files - user should generate proper ones from https://glad.dav1d.de/
    Write-Host "NOTE: Please generate GLAD from https://glad.dav1d.de/ with OpenGL 3.3 Core" -ForegroundColor Magenta
    Write-Host "      and place files in deps/glad/include/glad/ and deps/glad/src/" -ForegroundColor Magenta
}

# Download ImGui
$ImguiDir = Join-Path $DepsDir "imgui"
if (!(Test-Path $ImguiDir)) {
    Write-Host "Downloading ImGui..." -ForegroundColor Yellow
    $ImguiUrl = "https://github.com/ocornut/imgui/archive/refs/tags/v1.90.1.zip"
    $ImguiZip = Join-Path $DepsDir "imgui.zip"
    
    Invoke-WebRequest -Uri $ImguiUrl -OutFile $ImguiZip
    Expand-Archive -Path $ImguiZip -DestinationPath $DepsDir -Force
    Rename-Item (Join-Path $DepsDir "imgui-1.90.1") $ImguiDir
    Remove-Item $ImguiZip
    Write-Host "ImGui downloaded" -ForegroundColor Green
}

# Download Spout SDK
$SpoutDir = Join-Path $DepsDir "spout"
if (!(Test-Path $SpoutDir)) {
    Write-Host "Downloading Spout SDK..." -ForegroundColor Yellow
    
    # Clone Spout2 repository
    git clone --depth 1 https://github.com/leadedge/Spout2.git (Join-Path $DepsDir "Spout2")
    
    # Create our spout directory structure
    New-Item -ItemType Directory -Path $SpoutDir | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $SpoutDir "include") | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $SpoutDir "lib") | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $SpoutDir "bin") | Out-Null
    
    # Copy headers
    $Spout2Dir = Join-Path $DepsDir "Spout2\SPOUTSDK\SpoutDirectX\SpoutDX"
    Copy-Item (Join-Path $Spout2Dir "SpoutDX.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $Spout2Dir "SpoutDX.cpp") (Join-Path $SpoutDir "include\")
    
    $SpoutGLDir = Join-Path $DepsDir "Spout2\SPOUTSDK\SpoutGL"
    Copy-Item (Join-Path $SpoutGLDir "SpoutCommon.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutCopy.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutCopy.cpp") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutFrameCount.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutFrameCount.cpp") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutSenderNames.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutSenderNames.cpp") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutSharedMemory.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutSharedMemory.cpp") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutUtils.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutGLDir "SpoutUtils.cpp") (Join-Path $SpoutDir "include\")
    
    $SpoutDXDir = Join-Path $DepsDir "Spout2\SPOUTSDK\SpoutDirectX"
    Copy-Item (Join-Path $SpoutDXDir "SpoutDirectX.h") (Join-Path $SpoutDir "include\")
    Copy-Item (Join-Path $SpoutDXDir "SpoutDirectX.cpp") (Join-Path $SpoutDir "include\")
    
    Write-Host "Spout SDK downloaded and extracted" -ForegroundColor Green
    Write-Host "NOTE: You need to build Spout.lib from source or get prebuilt binaries" -ForegroundColor Magenta
}

# Check CUDA
Write-Host "`nChecking CUDA installation..." -ForegroundColor Yellow
$CudaPath = $env:CUDA_PATH
if ($CudaPath) {
    Write-Host "CUDA found at: $CudaPath" -ForegroundColor Green
} else {
    Write-Host "WARNING: CUDA_PATH not set. Make sure CUDA Toolkit is installed." -ForegroundColor Red
}

Write-Host "`nASIO SDK setup (optional but recommended for low latency):" -ForegroundColor Yellow
Write-Host "ACTION REQUIRED: Download ASIO SDK from https://www.steinberg.net/asiosdk" -ForegroundColor Magenta
Write-Host "Extract SDK into: deps/asio/ (should contain deps/asio/ASIOSDK/common/asio.h)" -ForegroundColor Magenta
Write-Host "If deps/asio/ASIOSDK/common/asio.h is present, CMake will auto-enable HAVE_ASIO=1" -ForegroundColor Cyan

# Build
if ($Build) {
    Write-Host "`nBuilding project..." -ForegroundColor Yellow
    
    $BuildDir = Join-Path $ProjectRoot "build"
    if ($Clean -and (Test-Path $BuildDir)) {
        Remove-Item -Recurse -Force $BuildDir
    }
    
    if (!(Test-Path $BuildDir)) {
        New-Item -ItemType Directory -Path $BuildDir | Out-Null
    }
    
    Push-Location $BuildDir
    try {
        cmake .. -G "Visual Studio 17 2022" -A x64
        cmake --build . --config Release
        
        Write-Host "`nBuild complete!" -ForegroundColor Green
        Write-Host "Executable: $BuildDir\Release\AVA 10.3.exe" -ForegroundColor Cyan
    }
    finally {
        Pop-Location
    }
}

Write-Host "`nSetup complete!" -ForegroundColor Green
Write-Host "`nNext steps:"
Write-Host "1. Generate GLAD from https://glad.dav1d.de/ (OpenGL 3.3 Core, C/C++)"
Write-Host "2. Place glad.h in deps/glad/include/glad/"
Write-Host "3. Place khrplatform.h in deps/glad/include/KHR/"
Write-Host "4. Place glad.c in deps/glad/src/"
Write-Host "5. Build Spout.lib or obtain prebuilt binaries"
Write-Host "6. Run: .\setup.ps1 -Build"
