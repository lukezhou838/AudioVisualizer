# AudioVisualizerRT-Review - Installation Guide

## Quick Start (Pre-built Distribution)

If you received a pre-built distribution package:

1. **Extract** the ZIP file to any location
2. **Run** `run.bat` or `AudioVisualizerRT-Review.exe`
3. **Connect** to TouchDesigner using the Spout sender names below

### Required Drivers

| Component | Minimum Version | Download |
|-----------|-----------------|----------|
| NVIDIA Driver | 535.x or later | [nvidia.com/drivers](https://www.nvidia.com/drivers) |
| Visual C++ Runtime | 2022 (14.x) | [Microsoft VC++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe) |

### Optional Runtime

If CUDA DLLs are not included in the distribution:
- Install [CUDA Toolkit 12.x](https://developer.nvidia.com/cuda-downloads) (runtime components only)

---

## Building from Source

### Prerequisites

| Software | Version | Purpose |
|----------|---------|---------|
| Visual Studio 2022 | 17.x | C++ Compiler |
| CMake | 3.20+ | Build system |
| CUDA Toolkit | 12.x or 13.x | GPU acceleration |
| Git | Latest | Dependency management |

### Step 1: Clone/Download Project

```powershell
# If starting fresh
git clone <repository-url>
cd AudioVisualizerRT-Review
```

### Step 2: Download Dependencies

```powershell
# Run the setup script to download Spout and other dependencies
.\setup.ps1
```

### Step 3: Configure Build

```powershell
# Create build directory
mkdir build
cd build

# Configure with your CUDA version
# Replace v13.0 with your installed version (v12.4, v12.0, etc.)
cmake -G "Visual Studio 17 2022" -A x64 -T cuda="C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.0" ..
```

### Step 4: Build

```powershell
# Build Release configuration
cmake --build . --config Release
```

### Step 5: Run

```powershell
.\Release\AudioVisualizerRT-Review.exe
```

---

## Creating Distribution Package

```powershell
# From project root
.\deploy.ps1 -CreateZip

# Package will be created in .\deploy\AudioVisualizerRT-Review\
# ZIP file will be created at .\deploy\AudioVisualizerRT-Review-portable.zip
```

---

## TouchDesigner Setup

### 1. Create Spout In TOP

| Parameter | Value |
|-----------|-------|
| Operator Type | Syphon Spout In |
| Sender Name | `AudioVisualizerRT-Review` |
| Pixel Format | `32-bit float (RGBA)` |

### 2. Create Spout Out TOP

| Parameter | Value |
|-----------|-------|
| Operator Type | Syphon Spout Out |
| Sender Name | `AudioVisualizerRT-Review_Return` |
| Pixel Format | `32-bit float (RGBA)` |

### 3. Connect the Chain

```
Spout In → [Your Processing] → Spout Out
```

**⚠️ CRITICAL**: Do **NOT** use `HSV to RGB TOP` or `RGB to HSV TOP` in the audio processing chain. The data is already encoded; these operators will corrupt it.

---

## Verification Tests

### Test 1: Internal Bypass
```powershell
.\AudioVisualizerRT-Review.exe --bypass-all
```
- Tests: FFT, encoding, decoding, IFFT
- Skips: All Spout transport
- **Expected**: Clean audio passthrough

### Test 2: Spout Loopback
```powershell
.\AudioVisualizerRT-Review.exe --bypass-spout
```
- Tests: All internal + Spout GPU transfer
- Skips: TouchDesigner
- **Expected**: Clean audio passthrough

### Test 3: Full Round-Trip
1. Start AudioVisualizerRT-Review
2. Start TouchDesigner with Spout In/Out connected
3. Play audio
- **Expected**: Audio passes through TouchDesigner and back

---

## Troubleshooting Installation

### "DLL not found" Errors

| Missing DLL | Solution |
|-------------|----------|
| `cudart64_*.dll` | Install CUDA Toolkit or copy from `C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\vXX.X\bin` |
| `cufft64_*.dll` | Same as above |
| `Spout.dll` | Run `setup.ps1` or copy from Spout SDK |
| `vcruntime140.dll` | Install Visual C++ Redistributable 2022 |

### "CUDA Error" on Startup

1. Verify NVIDIA GPU is present: `nvidia-smi` in Command Prompt
2. Update NVIDIA drivers to latest version
3. Ensure CUDA Toolkit version matches built executable

### No Audio Output

1. Check Windows Sound settings for correct output device
2. Verify WASAPI status shows "HEALTHY" in GUI
3. Try `--bypass-all` mode to isolate issue

### Application Crashes on Launch

1. Run from Command Prompt to see error messages:
   ```powershell
   cd <install-dir>
   .\AudioVisualizerRT-Review.exe
   ```
2. Check Windows Event Viewer for crash details
3. Verify all DLLs are present in application directory

---

## System Requirements

### Minimum

| Component | Requirement |
|-----------|-------------|
| OS | Windows 10 64-bit |
| CPU | Dual-core 2.5 GHz |
| RAM | 4 GB |
| GPU | NVIDIA GTX 1050 (CUDA 6.1) |
| VRAM | 2 GB |

### Recommended

| Component | Requirement |
|-----------|-------------|
| OS | Windows 11 64-bit |
| CPU | Quad-core 3.0 GHz |
| RAM | 8 GB |
| GPU | NVIDIA RTX 2060+ (CUDA 7.5+) |
| VRAM | 6 GB |

### Storage

- Application + dependencies: ~50 MB
- Temporary files: ~100 MB

---

## Support & Documentation

| Document | Contents |
|----------|----------|
| [README.md](README.md) | Project overview |
| [PROFESSIONAL_MANUAL.md](PROFESSIONAL_MANUAL.md) | Full technical documentation |
| [CMAKE_CUDA_BUILD_GUIDE.md](CMAKE_CUDA_BUILD_GUIDE.md) | Detailed build instructions |

---

## License

See LICENSE file for licensing information.
