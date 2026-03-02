# AudioVisualizerRT-Review

Real-time audio-to-visual encoder/decoder with CUDA-accelerated STFT processing. This application captures audio via WASAPI, transforms it to a visual representation using Short-Time Fourier Transform (STFT), sends the visual to external applications (TouchDesigner) via Spout/Shared Memory, receives processed visuals back, and reconstructs audio using inverse STFT.

## Overview

```
┌─────────────────────────────────────────────────────────────────────────────┐
│                       AudioVisualizerRT-Review Pipeline                     │
├─────────────────────────────────────────────────────────────────────────────┤
│                                                                             │
│  ┌──────────┐    ┌──────────┐    ┌─────────────┐    ┌──────────────────┐   │
│  │  WASAPI  │───▶│   STFT   │───▶│ HSV Encode  │───▶│  Spout/SharedMem │   │
│  │  Input   │    │  (CUDA)  │    │ Freq→Visual │    │     Output       │   │
│  └──────────┘    └──────────┘    └─────────────┘    └──────────────────┘   │
│                                                              │              │
│                                          TouchDesigner ◄─────┘              │
│                                                 │                           │
│  ┌──────────┐    ┌──────────┐    ┌─────────────┐    ┌──────────────────┐   │
│  │  WASAPI  │◀───│  iSTFT   │◀───│ HSV Decode  │◀───│  Spout/SharedMem │   │
│  │  Output  │    │  (CUDA)  │    │ Visual→Freq │    │      Input       │   │
│  └──────────┘    └──────────┘    └─────────────┘    └──────────────────┘   │
│                                                                             │
└─────────────────────────────────────────────────────────────────────────────┘
```

## Features

- **GPU-Accelerated FFT**: Uses CUDA cuFFT for high-performance spectral analysis
- **Direct WASAPI Audio**: Low-latency audio input/output with comprehensive diagnostics
- **Dual Transport**: Both Shared Memory and Spout support for TouchDesigner communication
- **Visual Display**: Real-time visualization of send/receive frames (toggleable)
- **Audio Diagnostics**: Ring buffer monitoring, WASAPI-level diagnostics, dropout detection
- **Audio Protection**: NaN/Inf detection and sample clamping to prevent crackling
- **Configurable Processing**:
  - FFT sizes: 1024, 2048, 4096, 8192, 16384
  - Hop sizes: 128, 256, 512, 1024, 2048, 4096
  - Window functions: Hann, Hamming, Blackman, Kaiser
  - Image sizes: 64, 128, 256, 512, 1024

## Requirements

- Windows 10/11
- NVIDIA GPU with CUDA support (Compute Capability 7.5+)
- CUDA Toolkit 11.0+
- Visual Studio 2022
- CMake 3.22+

## Building

### 1. Install Prerequisites

1. Install [CUDA Toolkit](https://developer.nvidia.com/cuda-toolkit)
2. Install [Visual Studio 2022](https://visualstudio.microsoft.com/) with C++ workload
3. Install [CMake](https://cmake.org/)

### 2. Setup Dependencies

```powershell
.\setup.ps1 -DownloadAll
```

### 3. Build

```powershell
.\setup.ps1 -Build
```

## Usage

### List Audio Devices

```bash
AudioVisualizerRT-Review.exe --list-devices
```

### Basic Usage

```bash
# Use default devices
AudioVisualizerRT-Review.exe

# Specify input and output devices
AudioVisualizerRT-Review.exe -i 0 -o 1

# Custom FFT and image settings
AudioVisualizerRT-Review.exe -f 4096 -p 512 -s 256

# Spout only (no shared memory)
AudioVisualizerRT-Review.exe -t spout

# No display (headless)
AudioVisualizerRT-Review.exe --no-display
```

### Command Line Options

| Option | Description | Default |
|--------|-------------|---------|
| `-i, --input <id>` | Input device ID | Default device |
| `-o, --output <id>` | Output device ID | Default device |
| `-f, --fft <size>` | FFT size | 4096 |
| `-p, --hop <size>` | Hop size | 1024 |
| `-s, --size <pixels>` | Image size | 256 |
| `-r, --samplerate <hz>` | Sample rate | 44100 |
| `-w, --window <type>` | Window function (0-3) | 0 (Hann) |
| `-t, --transport <mode>` | sharedmem, spout, or both | both |
| `--send-name <name>` | Sender name | AudioVisualizerRT-Review |
| `--receive-name <name>` | Receiver name | AudioVisualizerRT-Review_Return |
| `--no-display` | Disable visual display | |

## TouchDesigner Integration

### Spout (Recommended for Free TD)

1. Add **Spout In TOP** and set it to receive from `AudioVisualizerRT-Review`
2. Process your visuals
3. Add **Spout Out TOP** and name it `AudioVisualizerRT-Review_Return`

### Shared Memory (Commercial TD Required)

1. Add **Shared Mem In TOP** with key `AudioVisualizerRT-Review`
2. Process your visuals  
3. Add **Shared Mem Out TOP** with key `AudioVisualizerRT-Review_Return`

## Visual Mapping

The audio is encoded to visuals using HSV color space:

- **Hue**: Frequency (logarithmic scale, 20Hz-20kHz)
  - Red = Low frequencies
  - Yellow = Low-mid frequencies
  - Green = Mid frequencies
  - Cyan = High-mid frequencies
  - Blue = High frequencies
  - Violet = Very high frequencies

- **Saturation**: Amplitude (dB scale, -120dB to 0dB)
  - Low saturation = Quiet
  - High saturation = Loud

- **Value**: Phase (-π to +π)
  - Encodes phase information for reconstruction
  - Maps [-π, +π] to [0, 1]

## Performance

| FFT Size | Hop Size | Frame Rate | Latency |
|----------|----------|------------|---------|
| 4096 | 256 | 172 fps | ~6ms |
| 4096 | 512 | 86 fps | ~12ms |
| 4096 | 1024 | 43 fps | ~23ms |
| 4096 | 2048 | 22 fps | ~46ms |
| 8192 | 1024 | 43 fps | ~23ms |
| 8192 | 2048 | 22 fps | ~46ms |

GPU FFT processing adds minimal overhead (~0.5ms for 4096-point FFT on RTX 4070).

## Troubleshooting

### No audio output
- Check device IDs with `--list-devices`
- Make sure input device has audio playing through it

### Display not showing
- Check if GLFW/OpenGL initialized correctly
- Try running with `--no-display` to test audio-only

### Spout not connecting
- Make sure TouchDesigner has Spout In/Out TOPs configured
- Check sender/receiver names match

### CUDA errors
- Verify CUDA Toolkit is installed
- Check GPU compute capability (requires 7.5+)
- Update NVIDIA drivers

## License

MIT License

## Recent Changes

### Audio Quality Improvements (January 2026)

- **WASAPI-Level Diagnostics**: Added comprehensive monitoring at the closest point to hardware output
  - Tracks dropped frames, GetBuffer failures, WASAPI buffer state
  - Reports output peak levels and buffer utilization
  
- **Audio Data Sanitization**: Prevents crackling/popping from corrupt audio data
  - NaN/Inf detection and replacement with silence
  - Sample clamping to prevent harsh clipping distortion
  
- **Ring Buffer Monitoring**: Tracks underruns/overruns with timing information
  - Reports buffer health status
  - Identifies startup vs. ongoing dropout issues

- **Device Format Analysis**: Reports native sample rates and format compatibility
  - Detects sample rate mismatches between input/output devices
  - Reports WASAPI buffer sizes for latency analysis
