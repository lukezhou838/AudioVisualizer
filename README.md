# Audio Visualizer VST Plugin

Real-time audio to visual converter VST3 plugin with Spout integration for TouchDesigner.

## Features

- **Real-time FFT analysis** - Converts audio to spectral representation
- **HSV encoding** - Frequency→Hue, Phase→Saturation, Amplitude→Value
- **Spout integration** - Send/receive textures to/from TouchDesigner
- **Lossless round-trip** - When TD passes through unchanged, audio is preserved
- **Configurable parameters**:
  - Image size: 64, 128, 256, 512, 1024
  - Hop size: 256-4096 (controls frame rate)
  - Dry/wet mix

## Requirements

- Windows 10/11
- Visual Studio 2022
- CMake 3.22+
- JUCE framework
- Spout SDK 2.007+

## Setup

### Quick Setup

```powershell
# Download dependencies and build
.\setup.ps1 -DownloadJuce -DownloadSpout -Build
```

### Manual Setup

1. Clone JUCE:
   ```
   git clone https://github.com/juce-framework/JUCE.git JUCE
   ```

2. Download Spout SDK from https://github.com/leadedge/Spout2/releases
   - Extract to `SpoutSDK/` folder
   - Should contain: `include/`, `lib/`, `bin/`

3. Build:
   ```
   mkdir build
   cd build
   cmake .. -G "Visual Studio 17 2022" -A x64
   cmake --build . --config Release
   ```

## Usage

### In Ableton Live / Any DAW

1. Install the VST3 plugin (copy to VST3 folder or use DAW's plugin manager)
2. Insert on an audio track
3. Configure:
   - **Image Size**: Larger = more frequency detail
   - **Hop Size**: Smaller = higher frame rate, more latency
   - **Dry/Wet**: Mix processed signal

### In TouchDesigner

1. Create a **Spout In TOP** named `AudioVisualizer_Out`
2. Process the visuals as desired
3. Create a **Spout Out TOP** named `AudioVisualizer_In`
4. Connect your processed output to the Spout Out

### Signal Flow

```
Audio In → FFT → HSV Encode → Spout Out → [TouchDesigner] → Spout In → HSV Decode → IFFT → Audio Out
```

## Latency

| Hop Size | FPS | Latency |
|----------|-----|---------|
| 256 | 172 | ~23ms |
| 512 | 86 | ~35ms |
| 1024 | 43 | ~70ms |
| 2048 | 21 | ~116ms |
| 4096 | 11 | ~185ms |

Total latency includes FFT window + Spout round-trip.

## Encoding Reference

| Channel | Meaning | Range |
|---------|---------|-------|
| Hue | Frequency | 20Hz-20kHz (log scale) |
| Saturation | Phase | -π to +π |
| Value | Amplitude | -80dB to 0dB |
| X Position | Pan | Left to Right |
| Y Position | Frequency row | Low (bottom) to High (top) |

## License

MIT License - see LICENSE file
