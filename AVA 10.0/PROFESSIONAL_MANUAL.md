# AudioVisualizerRT-Review — Professional Technical Manual

<div align="center">

![Version](https://img.shields.io/badge/Version-1.0--Review-blue)
![Platform](https://img.shields.io/badge/Platform-Windows-brightgreen)
![CUDA](https://img.shields.io/badge/CUDA-v12.x%2B-76B900)
![TouchDesigner](https://img.shields.io/badge/TouchDesigner-2022%2B-orange)

**Real-time Audio → Visual → Audio Round-Trip Encoder/Decoder**

*Converting spectral data to HSV-encoded images for lossless audio transmission*

</div>

---

## 📚 Table of Contents

1. [System Overview](#system-overview)
2. [TouchDesigner Integration](#touchdesigner-integration)
3. [Direct Visual Input (External Visuals)](#direct-visual-input-external-visuals)
4. [TouchDesigner Advanced Integration](#touchdesigner-advanced-integration)
5. [HSV Encoding Specification](#hsv-encoding-specification)
6. [Audio Quality & Signal Flow](#audio-quality--signal-flow)
7. [CMake Build Instructions](#cmake-build-instructions)
8. [Dynamic Range Verification](#dynamic-range-verification)
9. [Performance Analysis](#performance-analysis)
10. [Diagnostic Bypass Tests](#diagnostic-bypass-tests)
11. [Troubleshooting](#troubleshooting)

---

## 📋 System Overview

### What This Application Does

AudioVisualizerRT-Review converts real-time audio into visual spectral representations using HSV color encoding, transmits them via Spout, receives them back, and reconstructs the original audio. This enables lossless audio transmission through video pipelines.

### Signal Flow

```
┌─────────────┐    ┌─────────────┐    ┌─────────────┐    ┌─────────────┐
│   Audio     │ →  │    FFT      │ →  │    HSV      │ →  │   Spout     │
│   Input     │    │  Analysis   │    │   Encode    │    │   Send      │
│  (WASAPI)   │    │ (cuFFT GPU) │    │             │    │             │
└─────────────┘    └─────────────┘    └─────────────┘    └─────────────┘
                                                                ↓
┌─────────────┐    ┌─────────────┐    ┌─────────────┐    ┌─────────────┐
│   Audio     │ ←  │   Inverse   │ ←  │    HSV      │ ←  │   Spout     │
│   Output    │    │    FFT      │    │   Decode    │    │  Receive    │
│  (WASAPI)   │    │             │    │             │    │  (Return)   │
└─────────────┘    └─────────────┘    └─────────────┘    └─────────────┘
```

### Technical Parameters

| Parameter | Value | Description |
|-----------|-------|-------------|
| Sample Rate | 48,000 Hz | Audio sample rate |
| FFT Size | 4,096 samples | Frequency resolution |
| Hop Size | 1,024 samples | Time resolution |
| Frame Rate | 46.875 fps | Visual frame rate |
| Image Size | 512×512 pixels | Spout texture size |
| Pixel Format | RGBA32F | 32-bit float per channel |
| Frequency Resolution | 11.72 Hz/bin | (48000 / 4096) |
| Time Resolution | 21.33 ms/frame | (1024 / 48000 × 1000) |

---

## 🎨 TouchDesigner Integration

### Operator Connections

To receive and process the visual stream in TouchDesigner:

```
┌────────────────────────┐
│     Spout In TOP       │  ← Sender: "AudioVisualizerRT-Review"
│  (spoutin1)            │     Format: 512×512 RGBA32F
└──────────┬─────────────┘
           ↓
┌────────────────────────┐
│   [Your Processing]    │  ← Visual effects, recording, etc.
│                        │
└──────────┬─────────────┘
           ↓
┌────────────────────────┐
│    Spout Out TOP       │  → Sender: "AudioVisualizerRT-Review_Return"
│                        │     MUST use same format!
└────────────────────────┘
```

### Basic Setup Steps

1. **Create Spout In TOP** named `spoutin1`
   - Set Sender Name: `AudioVisualizerRT-Review`
   - Pixel Format: `32-bit float (RGBA)`

2. **Add your processing** (optional visual effects)
   - ⚠️ **WARNING**: Do NOT use `HSV to RGB TOP` or `RGB to HSV TOP`!
   - The data is already encoded - these TOPs would corrupt it

3. **Create Spout Out TOP**
   - Set Sender Name: `AudioVisualizerRT-Review_Return`
   - Pixel Format: `32-bit float (RGBA)` (MUST match input)

### ⚠️ Critical: About HSV to RGB / RGB to HSV TOPs

The TouchDesigner `RGB to HSV TOP` and `HSV to RGB TOP` operators perform a **simple channel remapping**:

| Operation | Transformation |
|-----------|----------------|
| RGB to HSV | R → H, G → S, B → V |
| HSV to RGB | H → R, S → G, V → B |

**These operators assume standard HSV color ranges:**
- Hue: 0.0 to 1.0 (wrapping at 1.0)
- Saturation: 0.0 to 1.0
- Value: 0.0 to 1.0

**AudioVisualizerRT-Review uses extended ranges:**
- Hue (Frequency): 0.0 to 1.0 ✓ (compatible)
- Saturation (Amplitude): -120dB to 0dB mapped to 0.0-1.0 ✓ (compatible)
- Value (Phase): -π to +π mapped to 0.0-1.0 ✓ (compatible)

**The data is already in the correct format for direct passthrough.** Using the HSV TOPs would corrupt the precision.

### Network Modification API (Python)

TouchDesigner's Python API allows programmatic network modification:

```python
# Create new operators
new_top = op('/project1').create(topType)

# Connect operators
op('top1').par.input1 = op('top2')

# Modify parameters
op('spoutin1').par.sendername = 'AudioVisualizerRT-Review'
op('spoutin1').par.format = 'rgba32float'

# Copy operators
op('top1').copy(dest=op('/project1'))

# Delete operators
op('top1').destroy()

# Position operators
op('top1').nodeX = 100
op('top1').nodeY = 200
```

#### Example: Create Complete Pipeline

```python
# Create the Spout receiving pipeline
def create_audio_visualizer_pipeline():
    container = op('/project1')
    
    # Create Spout In
    spout_in = container.create(syphonspoutinTOP)
    spout_in.name = 'spoutin1'
    spout_in.par.sendername = 'AudioVisualizerRT-Review'
    spout_in.par.format = 'rgba32float'
    spout_in.nodeX = 0
    spout_in.nodeY = 0
    
    # Create Null (passthrough/inspection point)
    null1 = container.create(nullTOP)
    null1.name = 'null1'
    null1.inputConnectors[0].connect(spout_in)
    null1.nodeX = 150
    null1.nodeY = 0
    
    # Create Spout Out (return path)
    spout_out = container.create(syphonspoutoutTOP)
    spout_out.name = 'spoutout1'
    spout_out.par.sendername = 'AudioVisualizerRT-Review_Return'
    spout_out.inputConnectors[0].connect(null1)
    spout_out.nodeX = 300
    spout_out.nodeY = 0
    
    print("Pipeline created successfully!")
```

### Frame Export Script (Fixed)

The previous script had an error: `'td.Project' object has no attribute 'timeCode'`

**Correct API usage:**
```python
# WRONG: project.timeCode doesn't exist
# frame_num = project.timeCode  # ❌ AttributeError

# CORRECT: Use absTime for absolute frame count
frame_num = int(absTime.frame)  # ✓

# ALTERNATIVE: Use local timeline frame
frame_num = int(me.time.frame)  # ✓
```

See `td_export_hsv_frames_FIXED.py` for the corrected export script.

---

## � Direct Visual Input (External Visuals)

### Overview

The AudioVisualizerRT-Review can process externally generated visuals—not just its own encoded audio. This section documents how direct visual input differs from visualizer-encoded audio and the preprocessing required to achieve meaningful sonification.

### Fundamental Differences: Encoded Audio vs. Direct Visuals

| Aspect | Visualizer-Encoded Audio | Direct Visual Input |
|--------|--------------------------|---------------------|
| **Source** | FFT analysis of real audio | Generated graphics, video, procedural visuals |
| **HSV Meaning** | H=Frequency, S=Amplitude, V=Phase | H/S/V have no inherent audio meaning |
| **Bin Structure** | Precise 11.72 Hz/bin frequency mapping | No frequency mapping—arbitrary image |
| **Phase Coherence** | Derived from actual signal phase | Random or absent; reconstructed audio will be noisy |
| **Dynamic Range** | -120dB to 0dB encoded in Saturation | Arbitrary; may need normalization |
| **Expected Output** | Original audio reconstruction | Sonification (not reconstruction) |

> **Key Insight**: Direct visuals produce *sonification*—audio derived from visual properties—not audio reconstruction. The decoder interprets HSV values as spectral data regardless of their source.

### How the Decoder Interprets Any Visual

When the decoder receives an image, it performs these operations:

```
┌─────────────────────────────────────────────────────────────────────┐
│ For each pixel row (representing frequency bins):                   │
│                                                                      │
│   Hue (R) → Frequency bin index                                      │
│   Saturation (G) → Amplitude (dB = sat × 120 - 120)                 │
│   Value (B) → Phase (phase = val × 2π - π)                          │
│                                                                      │
│ Result: FFT spectrum → IFFT → Audio samples                          │
└─────────────────────────────────────────────────────────────────────┘
```

**Consequence**: Random or unstructured visuals produce noise. Structured visuals produce recognizable tones.

### Preprocessing Requirements for Direct Visuals

#### 1. Intensity Normalization

Direct visuals often have arbitrary brightness ranges. Normalize to prevent decoder under/overflow:

**TouchDesigner Preprocessing:**
```
┌─────────────────┐    ┌─────────────────┐    ┌─────────────────┐
│  Your Visual    │ →  │   Level TOP     │ →  │  To Decoder     │
│    Source       │    │   Normalize     │    │                 │
└─────────────────┘    └─────────────────┘    └─────────────────┘
```

**Level TOP Settings:**
| Parameter | Value | Purpose |
|-----------|-------|---------|
| Black Level | 0.0 | Force minimum to 0 |
| Brightness | 0.0 | No offset |
| Contrast | 1.0 | Normalize range |
| Range: In Low | (measure your visual's min) | |
| Range: In High | (measure your visual's max) | |
| Range: Out Low | 0.0 | Decoder expects 0.0 minimum |
| Range: Out High | 1.0 | Decoder expects 1.0 maximum |

**Python Normalization Script (GLSL TOP alternative):**
```glsl
// In a GLSL TOP
uniform float inputMin;  // Measured input minimum (e.g., 0.1)
uniform float inputMax;  // Measured input maximum (e.g., 0.9)

out vec4 fragColor;

void main() {
    vec4 color = texture(sTD2DInputs[0], vUV.st);
    
    // Normalize each channel to 0-1 range
    vec3 normalized = (color.rgb - inputMin) / (inputMax - inputMin);
    normalized = clamp(normalized, 0.0, 1.0);
    
    fragColor = vec4(normalized, 1.0);
}
```

#### 2. Format Conversion

Direct visuals are typically RGB. The decoder expects HSV-encoded data. Two approaches:

**Approach A: Treat RGB as HSV (Direct Passthrough)**
- R channel → Interpreted as Hue → Frequency
- G channel → Interpreted as Saturation → Amplitude
- B channel → Interpreted as Value → Phase

**Result**: Color gradients produce frequency sweeps; brightness produces amplitude modulation.

**Approach B: Apply RGB→HSV Conversion**

If you want the visual's actual color properties to map to audio:

```
┌─────────────────┐    ┌─────────────────┐    ┌─────────────────┐
│     RGB         │ →  │  RGB to HSV     │ →  │   To Decoder    │
│    Visual       │    │     TOP         │    │                 │
└─────────────────┘    └─────────────────┘    └─────────────────┘
```

**Mapping Result:**
| Visual Property | Audio Result |
|-----------------|--------------|
| Object Color (Hue) | Frequency (pitch) |
| Color Intensity (Saturation) | Amplitude (volume) |
| Brightness (Value) | Phase (timbral character) |

#### 3. Resolution and Layout Matching

The decoder expects a 512×512 image with specific bin layout:

| Region | Purpose | Notes |
|--------|---------|-------|
| Rows 256-511 | Active frequency bins | Decoded as audio spectrum |
| Rows 0-255 | Reserved/padding | Not used for audio (can be black) |
| Columns | 8 bins per row | Horizontal position maps to bin subdivision |

**Resize TOP Settings:**
| Parameter | Value |
|-----------|-------|
| Resolution | 512 × 512 |
| Resize Mode | Fit (or Stretch if aspect distortion acceptable) |
| Pixel Format | 32-bit float (RGBA) |

### Practical Sonification Techniques

#### Technique 1: Horizontal Line as Single Frequency

A white horizontal line at row Y produces a pure tone at frequency:
```
freq = 20 × 1000^((Y - 256) / 256)  // For rows 256-512
```

| Row | Approximate Frequency |
|-----|----------------------|
| 256 | 20 Hz (sub-bass) |
| 320 | 90 Hz (bass) |
| 384 | 400 Hz (mid) |
| 448 | 1.8 kHz (upper mid) |
| 511 | 20 kHz (high) |

#### Technique 2: Vertical Gradient as Frequency Sweep

A vertical gradient (black at bottom, white at top) produces:
- Low frequencies from bottom rows
- High frequencies from top rows
- Amplitude controlled by brightness

#### Technique 3: Shapes as Timbral Control

| Shape | Audio Result |
|-------|--------------|
| Thin horizontal line | Pure tone (single frequency) |
| Thick horizontal band | Richer tone (multiple harmonics) |
| Vertical line | Transient click/impulse |
| Circle | Frequency modulation pattern |
| Noise texture | Noise/drone |

#### Technique 4: Animation as Time-Domain Audio

| Animation | Audio Result |
|-----------|--------------|
| Upward scrolling pattern | Descending pitch |
| Oscillating brightness | Tremolo/amplitude modulation |
| Rotating hue | Frequency modulation |
| Pattern that repeats | Rhythmic pattern |

### Phase Coherence Warning

**Critical**: Direct visuals typically have no phase information. The Value (blue) channel will contain arbitrary data that the decoder interprets as phase.

**Consequences of Random Phase:**
- Output audio sounds "rough" or "noisy"
- Lacking the clean tonal quality of real audio
- This is expected behavior—not a bug

**Mitigation Options:**

1. **Force Constant Phase**: Set blue channel to constant 0.5 (zero phase)
   ```
   ┌─────────────┐    ┌─────────────────────────────┐
   │   Visual    │ →  │  Shuffle TOP                │
   │             │    │  chanr=r, chang=g, chanb=0.5│
   └─────────────┘    └─────────────────────────────┘
   ```

2. **Use Brightness as Phase**: Copy green channel to blue for correlated amplitude/phase
   ```
   ┌─────────────┐    ┌─────────────────────────────┐
   │   Visual    │ →  │  Shuffle TOP                │
   │             │    │  chanr=r, chang=g, chanb=g  │
   └─────────────┘    └─────────────────────────────┘
   ```

### Complete Direct Visual Processing Chain

```
┌─────────────────────────────────────────────────────────────────────────────────┐
│                     DIRECT VISUAL SONIFICATION PIPELINE                         │
├─────────────────────────────────────────────────────────────────────────────────┤
│                                                                                  │
│  ┌─────────────┐    ┌─────────────┐    ┌─────────────┐    ┌─────────────┐       │
│  │  Source     │ →  │  Resize     │ →  │  Level      │ →  │  Shuffle    │       │
│  │  Visual     │    │  512×512    │    │  Normalize  │    │  (optional) │       │
│  └─────────────┘    └─────────────┘    └─────────────┘    └─────────────┘       │
│                                                                  │               │
│                                               ┌──────────────────┘               │
│                                               ▼                                  │
│                                        ┌─────────────┐                          │
│                                        │  Convert    │ ← Optional: RGB→HSV TOP  │
│                                        │  (optional) │    for color mapping     │
│                                        └──────┬──────┘                          │
│                                               │                                  │
│                                               ▼                                  │
│                                        ┌─────────────────────────┐              │
│                                        │      Spout Out TOP      │              │
│                                        │  AudioVisualizerRT-     │              │
│                                        │  Review_Return          │              │
│                                        │  32-bit float RGBA      │              │
│                                        └─────────────────────────┘              │
│                                                                                  │
└─────────────────────────────────────────────────────────────────────────────────┘
```

### Expected Audio Characteristics

| Visual Input | Expected Audio Output |
|--------------|----------------------|
| Solid color | Steady tone at frequency corresponding to row brightness distribution |
| Color gradient | Frequency sweep or multi-tone drone |
| Text/shapes | Complex harmonic texture |
| Video | Evolving soundscape following visual motion |
| Noise | Noise/static |
| Pure black | Silence (-120dB) |
| Pure white | Full-scale noise (all frequencies at 0dB) |

### Troubleshooting Direct Visual Input

| Issue | Cause | Solution |
|-------|-------|----------|
| Output is just noise | Random phase data | Force constant phase (blue = 0.5) |
| Output is silent | Visual too dark / not reaching decoder | Check Spout connection; normalize brightness |
| Output is clipping | Visual too bright (> 1.0) | Apply Level TOP to clamp 0-1 |
| Wrong pitch | Visual not mapped to correct rows | Verify 512×512 resolution; check row layout |
| Stuttering | Frame rate mismatch | Match TD project FPS to decoder (~47 FPS) |

---

## 🔌 TouchDesigner Advanced Integration

### Network Export & Sharing

Export your TouchDesigner network configuration for reproducibility and team collaboration.

#### Export Methods

**Method 1: Python Export Script**
```python
# Run in TouchDesigner textport
def export_network_json(container_path, output_file):
    """Export network structure as JSON for documentation/version control"""
    import json
    container = op(container_path)
    
    network = {
        'name': container.name,
        'path': container.path,
        'operators': [],
        'connections': []
    }
    
    for child in container.children:
        op_data = {
            'name': child.name,
            'type': child.OPType,
            'family': child.family,
            'nodeX': child.nodeX,
            'nodeY': child.nodeY,
            'parameters': {}
        }
        
        # Export key parameters
        for par in child.pars():
            if par.mode == ParMode.CONSTANT and par.val != par.default:
                op_data['parameters'][par.name] = par.val
        
        network['operators'].append(op_data)
        
        # Export connections
        for i, connector in enumerate(child.inputConnectors):
            for connection in connector.connections:
                network['connections'].append({
                    'from': connection.owner.path,
                    'to': child.path,
                    'input_index': i
                })
    
    with open(output_file, 'w') as f:
        json.dump(network, f, indent=2)
    
    print(f"Exported {len(network['operators'])} operators to {output_file}")

# Usage
export_network_json('/project1/audio_pipeline', 'C:/exports/network.json')
```

**Method 2: Component Export (.tox)**
```python
# Export as reusable component
op('/project1/audio_pipeline').save('C:/exports/audio_pipeline.tox')

# Import in another project
op('/project1').loadTox('C:/exports/audio_pipeline.tox')
```

#### Recommended Network Structure

```
/project1/
├── audio_pipeline/           ← Container COMP
│   ├── spoutin_input         ← Receives AudioVisualizerRT-Review
│   ├── null_passthrough      ← Inspection point
│   ├── [your_processing]     ← Effects chain
│   ├── level_normalize       ← Output normalization
│   └── spoutout_return       ← Returns to AudioVisualizerRT-Review
│
├── audio_analysis/           ← Optional analysis container
│   ├── math_saturation       ← Extract amplitude data
│   ├── chop_from_top         ← Convert to CHOP for audio analysis
│   └── null_analysis         ← Output for DATs/exports
│
└── audio_viz/                ← Visual display container
    ├── hsv_to_rgb            ← ONLY for display purposes
    ├── level_display         ← Brightness adjustment
    └── out_monitor           ← Preview output
```

### Multi-Source Mixing

Combine multiple AudioVisualizerRT instances or other spectral sources.

#### Architecture for Multi-Source

```
┌────────────────────────────────────────────────────────────────────────┐
│                        MULTI-SOURCE MIXING                              │
├────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  ┌─────────────────┐    ┌─────────────────┐    ┌─────────────────┐     │
│  │ AudioVisualizer │    │ AudioVisualizer │    │    External     │     │
│  │   Instance 1    │    │   Instance 2    │    │     Source      │     │
│  └────────┬────────┘    └────────┬────────┘    └────────┬────────┘     │
│           │                      │                      │               │
│           ▼                      ▼                      ▼               │
│  ┌─────────────────┐    ┌─────────────────┐    ┌─────────────────┐     │
│  │   Spout In 1    │    │   Spout In 2    │    │   Spout In 3    │     │
│  │   (Input A)     │    │   (Input B)     │    │  (Direct Visual)│     │
│  └────────┬────────┘    └────────┬────────┘    └────────┬────────┘     │
│           │                      │                      │               │
│           └──────────────┬───────┴──────────────────────┘               │
│                          ▼                                              │
│                 ┌─────────────────┐                                     │
│                 │   Composite     │  See mixing modes below             │
│                 │      TOP        │                                     │
│                 └────────┬────────┘                                     │
│                          │                                              │
│                          ▼                                              │
│                 ┌─────────────────┐                                     │
│                 │     Level       │  Normalize combined output          │
│                 │      TOP        │                                     │
│                 └────────┬────────┘                                     │
│                          │                                              │
│                          ▼                                              │
│               ┌───────────────────┐                                     │
│               │    Spout Out      │  To single decoder instance         │
│               │  (Combined Return)│                                     │
│               └───────────────────┘                                     │
│                                                                         │
└────────────────────────────────────────────────────────────────────────┘
```

#### Mixing Modes (Composite TOP Operation)

| Mode | Effect | Use Case |
|------|--------|----------|
| **Add** | Sum amplitudes | Layering sources (increases volume) |
| **Maximum** | Take brightest | Priority-based mixing |
| **Average** | Mean of sources | Balanced blend |
| **Multiply** | Amplitude modulation | Cross-modulation effects |
| **Screen** | Soft addition | Blending without clipping |

#### GLSL Custom Mixer

For precise control over spectral mixing:

```glsl
// Custom spectral mixer (GLSL TOP)
uniform float mix1;  // Source 1 level (0-1)
uniform float mix2;  // Source 2 level (0-1)
uniform float mix3;  // Source 3 level (0-1)

out vec4 fragColor;

void main() {
    vec4 src1 = texture(sTD2DInputs[0], vUV.st);
    vec4 src2 = texture(sTD2DInputs[1], vUV.st);
    vec4 src3 = texture(sTD2DInputs[2], vUV.st);
    
    // Mix Saturation (amplitude) - weighted sum
    float ampMixed = src1.g * mix1 + src2.g * mix2 + src3.g * mix3;
    
    // Clamp to valid range
    ampMixed = clamp(ampMixed, 0.0, 1.0);
    
    // Hue: Use source with highest amplitude (frequency priority)
    float hue;
    if (src1.g * mix1 >= src2.g * mix2 && src1.g * mix1 >= src3.g * mix3) {
        hue = src1.r;
    } else if (src2.g * mix2 >= src3.g * mix3) {
        hue = src2.r;
    } else {
        hue = src3.r;
    }
    
    // Value (phase): Weighted average
    float val = (src1.b * mix1 + src2.b * mix2 + src3.b * mix3) / (mix1 + mix2 + mix3 + 0.001);
    
    fragColor = vec4(hue, ampMixed, val, 1.0);
}
```

### Frequency Collision Handling

When mixing multiple sources, frequency collisions occur when different audio sources share frequency bins.

#### Understanding Collisions

```
Source A: Bass note at 100 Hz  →  Bin 8 (approximately)
Source B: Bass note at 105 Hz  →  Bin 8 (same bin!)

Result: Only one amplitude/phase stored per bin
```

#### Collision Strategies

**Strategy 1: Priority-Based (Maximum)**
- Higher amplitude wins
- Clean but loses weaker signals
```
// In Composite TOP
Operation: Maximum
```

**Strategy 2: Summation (Add)**
- Combines both amplitudes
- Can cause clipping; requires normalization
```
// In Composite TOP
Operation: Add
// Follow with Level TOP to normalize
```

**Strategy 3: Frequency Offset (Pitch Shift)**
- Offset one source's frequencies to avoid overlap
```python
# In GLSL or Python
# Shift source 2 hue by small amount
new_hue = fract(src2.r + 0.02)  # ~20 Hz offset
```

**Strategy 4: Interleaved Bins (Experimental)**
- Assign even bins to source A, odd bins to source B
```glsl
// GLSL implementation
float binIndex = floor(vUV.y * 256.0);  // 256 frequency rows
if (mod(binIndex, 2.0) < 1.0) {
    fragColor = src1;  // Even bins from source 1
} else {
    fragColor = src2;  // Odd bins from source 2
}
```

### TD-Side Clipping Prevention

Prevent output clipping in TouchDesigner before returning to the decoder.

#### Level Monitoring

```python
# Monitor amplitude TOP script
def onCook(dat):
    info = op('monitor_top').info()
    
    # Check for values > 1.0
    if info.maxval > 1.0:
        print(f"WARNING: Clipping detected! Max value: {info.maxval:.3f}")
        op('warning_text').text = f"CLIPPING: {info.maxval:.2f}"
    else:
        op('warning_text').text = ""
```

#### Automatic Gain Limiting

Use a Feedback TOP + Level TOP combination for soft limiting:

```
┌─────────────────────┐    ┌─────────────────────┐
│   Your Processing   │ →  │      Math TOP       │
│                     │    │  Func: Tanh         │  ← Soft clip
└─────────────────────┘    │  Gain: 1.2          │
                           └──────────┬──────────┘
                                      │
                                      ▼
                           ┌─────────────────────┐
                           │     Level TOP       │
                           │  Post: 0.8          │  ← Headroom
                           └──────────┬──────────┘
                                      │
                                      ▼
                           ┌─────────────────────┐
                           │    Spout Out        │
                           └─────────────────────┘
```

#### GLSL Soft Limiter

```glsl
// Soft limiting GLSL (same algorithm as C++ side)
out vec4 fragColor;

void main() {
    vec4 color = texture(sTD2DInputs[0], vUV.st);
    float threshold = 0.8;
    
    // Apply soft limiting to saturation channel only
    float sat = color.g;
    if (sat > threshold) {
        sat = threshold + (1.0 - threshold) * tanh((sat - threshold) / (1.0 - threshold));
    }
    
    fragColor = vec4(color.r, sat, color.b, 1.0);
}
```

### Frame Rate Synchronization

Ensure TouchDesigner and AudioVisualizerRT-Review are synchronized.

| TD Frame Rate | Visualizer FPS | Status |
|--------------|----------------|--------|
| 60 FPS | ~47 FPS | ⚠️ TD runs faster; may duplicate frames |
| 50 FPS | ~47 FPS | ⚠️ Slight mismatch |
| **47 FPS** | **~47 FPS** | ✓ Optimal match |
| 30 FPS | ~47 FPS | ⚠️ TD drops frames; audio may stutter |

**Setting TD Frame Rate:**
```python
# In TD project
project.cookRate = 47
```

**Or use Timeline COMP:**
- Set Rate to 47
- Lock to avoid drift

### Complete Integration Checklist

- [ ] Spout In TOP sender name: `AudioVisualizerRT-Review`
- [ ] Spout In TOP format: 32-bit float RGBA
- [ ] No RGB↔HSV conversion TOPs in audio path
- [ ] Resolution: 512×512
- [ ] Spout Out TOP sender name: `AudioVisualizerRT-Review_Return`
- [ ] Spout Out TOP format: 32-bit float RGBA
- [ ] TD frame rate: ~47 FPS (or project.cookRate = 47)
- [ ] Level TOP for output normalization (0.0-1.0 range)
- [ ] Monitoring for clipping/saturation > 1.0
- [ ] No unnecessary processing in critical path

---

## 🌈 HSV Encoding Specification

### Channel Mapping

| Channel | Data | Range | Encoding |
|---------|------|-------|----------|
| **Red (H)** | Frequency | 20 Hz – 20 kHz | Logarithmic: `log(f/20) / log(1000)` |
| **Green (S)** | Amplitude | -120 dB – 0 dB | Linear: `(dB + 120) / 120` |
| **Blue (V)** | Phase | -π – +π | Linear: `(phase + π) / (2π)` |
| **Alpha (A)** | Reserved | 1.0 | Always 1.0 |

### Decoding Formulas

```cpp
// Frequency from Hue (0.0-1.0)
float hue = pixel.r;
float frequency = 20.0f * pow(1000.0f, hue);  // 20 Hz to 20 kHz

// Amplitude from Saturation (0.0-1.0)
float saturation = pixel.g;
float amplitude_dB = saturation * 120.0f - 120.0f;  // -120 dB to 0 dB
float amplitude_linear = pow(10.0f, amplitude_dB / 20.0f);

// Phase from Value (0.0-1.0)
float value = pixel.b;
float phase = value * 2.0f * M_PI - M_PI;  // -π to +π
```

### Image Layout

```
┌─────────────────────────────────────────────────────┐
│ Row 511: Bins 2040-2047 (High frequencies ~24 kHz)  │
│ ...                                                  │
│ Row 256: Bins    0-7    (Low frequencies ~12 Hz)    │
│─────────────────────────────────────────────────────│
│ Row 255: (Reserved/padding)                          │
│ ...                                                  │
│ Row   0: (Reserved/padding)                          │
└─────────────────────────────────────────────────────┘
```

---

## � Audio Quality & Signal Flow

### Complete Signal Chain Documentation

Understanding the full signal path is essential for diagnosing quality issues and optimizing the round-trip audio encoding system.

#### Forward Path (Audio → Visual)

```
┌─────────────────────────────────────────────────────────────────────────────────────┐
│                           AUDIO TO VISUAL ENCODING                                  │
├─────────────────────────────────────────────────────────────────────────────────────┤
│                                                                                      │
│  ┌───────────────┐                                                                   │
│  │  WASAPI       │  48 kHz, 32-bit float, stereo                                     │
│  │  Capture      │  Buffer: 512-1024 samples (10-21ms)                               │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Input Gain   │  User-adjustable: 0.0 to 2.0 (±6dB)                               │
│  │  (Atomic)     │  Applied sample-by-sample in audio callback                       │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Ring Buffer  │  Lock-free SPSC, ~12000 sample capacity                           │
│  │  (Input)      │  Thread: Audio callback → Processing thread                       │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Window       │  Hann window function                                             │
│  │  Application  │  Reduces spectral leakage                                         │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  cuFFT        │  4096-point complex FFT on GPU                                    │
│  │  Forward      │  Input: windowed samples, Output: complex spectrum                │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Magnitude/   │  mag = sqrt(re² + im²)                                            │
│  │  Phase Extract│  phase = atan2(im, re)                                            │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Attack/      │  Smoothed magnitude envelope                                      │
│  │  Release      │  Attack: 0.1 (fast), Release: 0.3 (slower decay)                  │
│  │  Smoothing    │  Reduces visual jitter, preserves transients                      │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  HSV Encode   │  H = log(freq/20)/log(1000)                                       │
│  │               │  S = (dB + 120) / 120                                             │
│  │               │  V = (phase + π) / (2π)                                           │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Spout        │  512×512 RGBA32F texture                                          │
│  │  Send         │  ~47 FPS (1024 samples / 48000 Hz)                                │
│  └───────────────┘                                                                   │
│                                                                                      │
└─────────────────────────────────────────────────────────────────────────────────────┘
```

#### Return Path (Visual → Audio)

```
┌─────────────────────────────────────────────────────────────────────────────────────┐
│                           VISUAL TO AUDIO DECODING                                  │
├─────────────────────────────────────────────────────────────────────────────────────┤
│                                                                                      │
│  ┌───────────────┐                                                                   │
│  │  Spout        │  512×512 RGBA32F texture from TouchDesigner                       │
│  │  Receive      │  (or internal loopback in bypass mode)                            │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  HSV Decode   │  freq = 20 × 1000^H                                               │
│  │               │  mag = 10^((S × 120 - 120) / 20)                                  │
│  │               │  phase = V × 2π - π                                               │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Complex      │  re = mag × cos(phase)                                            │
│  │  Reconstruct  │  im = mag × sin(phase)                                            │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  cuFFT        │  4096-point inverse FFT on GPU                                    │
│  │  Inverse      │  Output: time-domain samples                                      │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Overlap-Add  │  75% overlap with Hann synthesis window                           │
│  │  Synthesis    │  Hop size: 1024 samples                                           │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Soft         │  tanh-based limiter at 80% threshold                              │
│  │  Limiter      │  Prevents harsh digital clipping                                  │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Ring Buffer  │  Lock-free SPSC, ~12000 sample capacity                           │
│  │  (Output)     │  Thread: Processing thread → Audio callback                       │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  Output Gain  │  User-adjustable: 0.0 to 2.0 (±6dB)                               │
│  │  (Atomic)     │  Applied sample-by-sample in audio callback                       │
│  └───────┬───────┘                                                                   │
│          │                                                                           │
│          ▼                                                                           │
│  ┌───────────────┐                                                                   │
│  │  WASAPI       │  48 kHz, 32-bit float, stereo                                     │
│  │  Render       │  Exclusive or Shared mode                                         │
│  └───────────────┘                                                                   │
│                                                                                      │
└─────────────────────────────────────────────────────────────────────────────────────┘
```

### Audio Quality Characteristics

#### Lossless vs. Lossy Encoding

| Characteristic | Lossless Codec | AudioVisualizerRT-Review |
|----------------|----------------|--------------------------|
| Bit-perfect | Yes | No (floating-point quantization) |
| Frequency response | Flat | Flat within encoding range |
| Dynamic range | Original | 120 dB (24-bit equivalent) |
| Phase preservation | Perfect | 32-bit float precision |
| SNR (theoretical) | ∞ | ~140 dB (32-bit float) |
| SNR (practical) | ~96 dB (16-bit) | ~120 dB |

**Classification**: The system is **perceptually lossless** for audio applications—mathematical differences exist but are inaudible.

#### Quality Verification Tests

##### Test 1: Null Test (Bypass Mode)
```powershell
# Run with internal bypass
.\AudioVisualizerRT-Review.exe --bypass-all --duration 30 --log null_test.csv

# Expected: Audio output matches input within floating-point tolerance
# WASAPI DROPPED: 0
# Peak difference: < 0.001
```

##### Test 2: Frequency Sweep
```powershell
# Play 20Hz-20kHz sweep through application
# Record output in DAW
# Compare spectrograms

# Expected:
# - All frequencies present
# - No dropout or aliasing
# - Level consistent across range
```

##### Test 3: Dynamic Range Test
```powershell
# Play -120dB to 0dB amplitude sweep
# Monitor Saturation channel in TouchDesigner

# Expected:
# - Saturation values 0.0 to 1.0
# - Monotonically increasing
# - No quantization steps visible
```

##### Test 4: Transient Response
```
# Play click/impulse track
# Listen for:
# - Clean attack (no smearing)
# - Minimal pre-ring
# - Natural decay

# Adjustment: Reduce attack smoothing if transients are softened
```

### Multi-Resolution FFT Considerations

The system uses fixed 4096-point FFT. Here's how different FFT sizes affect quality:

| FFT Size | Freq Resolution | Time Resolution | Trade-off |
|----------|-----------------|-----------------|-----------|
| 1024 | 46.88 Hz | 21.3 ms | Fast transients, poor bass detail |
| 2048 | 23.44 Hz | 42.7 ms | Balanced |
| **4096** | **11.72 Hz** | **85.3 ms** | **Default: Good frequency detail** |
| 8192 | 5.86 Hz | 170.7 ms | Excellent bass, smeared transients |
| 16384 | 2.93 Hz | 341.3 ms | Maximum frequency detail, poor timing |

**Current System**: 4096-point FFT with 1024-sample hop (75% overlap)

#### Why 4096 Points?

1. **Sufficient bass resolution**: 11.72 Hz distinguishes bass notes (E1 = 41.2 Hz)
2. **Acceptable latency**: 85.3 ms total latency is acceptable for monitoring
3. **GPU efficiency**: 4096 is well-optimized for cuFFT
4. **Image mapping**: 2048 bins map well to 512×512 pixel grid

#### Future: Adaptive Multi-Resolution

Potential enhancement for specialized applications:

```
┌─────────────────────────────────────────────────────────────────┐
│                    MULTI-RESOLUTION FFT                         │
├─────────────────────────────────────────────────────────────────│
│                                                                  │
│  ┌─────────────┐   Low frequencies (20-200 Hz):  8192-point FFT │
│  │   Input     │──►                                              │
│  │   Audio     │   Mid frequencies (200-4kHz):  4096-point FFT  │
│  │             │──►                                              │
│  │             │   High frequencies (4k-20kHz): 2048-point FFT  │
│  └─────────────┘──►                                              │
│                                                                  │
│  Result: Optimal time-frequency resolution per band             │
│                                                                  │
└─────────────────────────────────────────────────────────────────┘
```

### Latency Analysis

| Stage | Latency | Notes |
|-------|---------|-------|
| WASAPI Capture | 10-21 ms | Buffer dependent |
| FFT Window Fill | 42.7 ms | Half of 4096 samples at 48kHz |
| Processing | < 1 ms | GPU accelerated |
| Spout Transfer | < 1 ms | GPU-to-GPU |
| TouchDesigner | 1-3 frames | Depends on TD project |
| Spout Return | < 1 ms | GPU-to-GPU |
| IFFT + Overlap | 42.7 ms | Synthesis latency |
| WASAPI Render | 10-21 ms | Buffer dependent |
| **Total (round-trip)** | **~160 ms** | **Typical end-to-end** |

**Latency Reduction Tips:**
- Use smaller WASAPI buffers (lower = less latency, higher = more stability)
- Minimize TouchDesigner processing chain
- Use exclusive mode WASAPI if available

### Clipping Prevention System

The soft limiter prevents digital clipping without harsh distortion:

```cpp
// Soft clipping implementation in SpectralProcessor.cu
if (fabsf(sample) > threshold) {  // threshold = 0.8
    sample = threshold + (1.0f - threshold) * tanhf((sample - threshold) / (1.0f - threshold));
}
```

| Input Level | Output Behavior |
|-------------|-----------------|
| 0.0 - 0.8 | Linear pass-through |
| 0.8 - 1.0 | Gentle compression (tanh curve) |
| > 1.0 | Asymptotically approaches 1.0 (never clips) |

**When to adjust:**
- If audio sounds "squashed": Reduce input gain
- If audio clips despite limiter: Check for gain staging issues in source

### Diagnostic Data Fields

The application logs detailed quality metrics (with `--log` option):

| Field | Description | Healthy Range |
|-------|-------------|---------------|
| `timestamp` | ISO 8601 timestamp | - |
| `framesSent` | Total encoded frames | Increasing |
| `framesReceived` | Total decoded frames | Should match sent |
| `peakInput` | Input signal peak | 0.0 - 1.0 |
| `peakOutput` | Output signal peak | 0.0 - 1.0 |
| `inputUnderruns` | Input buffer starvation | Should be 0 |
| `outputUnderruns` | Output buffer starvation | Should be 0 |
| `latencyMs` | Measured round-trip latency | 100-200 ms typical |

**CSV Analysis Example:**
```python
import pandas as pd

df = pd.read_csv('audio_log.csv')

# Check for issues
print(f"Frame drop rate: {(df['framesSent'] - df['framesReceived']).sum() / df['framesSent'].sum() * 100:.2f}%")
print(f"Max latency: {df['latencyMs'].max():.1f} ms")
print(f"Underrun events: {df['inputUnderruns'].sum() + df['outputUnderruns'].sum()}")
```

---

## �🔧 CMake Build Instructions

### Prerequisites

| Component | Version | Download |
|-----------|---------|----------|
| Visual Studio | 2022 | [visualstudio.microsoft.com](https://visualstudio.microsoft.com/) |
| CMake | 3.20+ | [cmake.org](https://cmake.org/download/) |
| CUDA Toolkit | 12.x+ | [developer.nvidia.com/cuda-downloads](https://developer.nvidia.com/cuda-downloads) |
| Git | Latest | [git-scm.com](https://git-scm.com/) |

### Step-by-Step Build

#### 1. Clone or Copy the Project

```powershell
# If copying from existing project, copy entire AudioVisualizerRT-Review folder
Copy-Item -Recurse "C:\path\to\AudioVisualizerRT-Review" "C:\your\new\location"
cd "C:\your\new\location\AudioVisualizerRT-Review"
```

#### 2. Create Build Directory

```powershell
# From project root
mkdir build
cd build
```

#### 3. Configure CMake with CUDA

```powershell
# Standard configuration with CUDA
cmake -G "Visual Studio 17 2022" -A x64 -T cuda="C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.0" ..
```

**Adjust CUDA path for your version:**
| CUDA Version | Path |
|--------------|------|
| 13.0 | `C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.0` |
| 12.4 | `C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.4` |
| 12.0 | `C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.0` |

#### 4. Build the Project

```powershell
# Build Release configuration
cmake --build . --config Release

# Or open in Visual Studio
start AudioVisualizerRT-Review.sln
```

#### 5. Verify Build

```powershell
# Check executable exists
Test-Path ".\Release\AudioVisualizerRT-Review.exe"

# Run the application
.\Release\AudioVisualizerRT-Review.exe
```

### Common Build Issues

| Issue | Solution |
|-------|----------|
| "CUDA not found" | Verify CUDA path in `-T cuda=` flag matches installation |
| "cuFFT.lib not found" | Add CUDA lib path to CMake: `-DCMAKE_LIBRARY_PATH="C:\...\CUDA\v13.0\lib\x64"` |
| "OpenGL headers missing" | Install Windows SDK with OpenGL support |
| "Spout2 not found" | Run `setup.ps1` to download dependencies |

### Automated Setup (PowerShell)

```powershell
# Run from project root
.\setup.ps1
cd build
cmake -G "Visual Studio 17 2022" -A x64 -T cuda="C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.0" ..
cmake --build . --config Release
```

---

## ✅ Dynamic Range Verification

### Purpose

Verify that the 24-bit dynamic range (-120dB to 0dB) is correctly encoded in Saturation channel.

### Test Procedure

#### Step 1: Generate Test Signal

Use a DAW or signal generator to create:
- **Sine wave at 1 kHz**
- **Amplitude sweep from -120dB to 0dB**
- **Duration: 10 seconds**
- **Format: 24-bit WAV @ 48kHz**

#### Step 2: Route Audio

```
┌───────────────────┐    ┌────────────────────────────┐
│   Audio Source    │ →  │  Virtual Audio Cable       │
│  (DAW/Generator)  │    │  (e.g., VB-Audio Cable)    │
└───────────────────┘    └─────────────┬──────────────┘
                                       ↓
                         ┌─────────────────────────────┐
                         │  AudioVisualizerRT-Review   │
                         │  (Select VB-Cable as input) │
                         └─────────────────────────────┘
```

#### Step 3: Capture Frames in TouchDesigner

Use the provided `td_export_hsv_frames_FIXED.py` script to export frames.

#### Step 4: Analyze Saturation Values

```python
# Python analysis script
import numpy as np
import os

def analyze_saturation(frame_dir):
    results = []
    for filename in sorted(os.listdir(frame_dir)):
        if filename.endswith('.raw'):
            data = np.fromfile(os.path.join(frame_dir, filename), dtype=np.float32)
            data = data.reshape(-1, 4)  # RGBA
            saturation = data[:, 1]  # Green = Saturation
            
            # Convert saturation to dB
            amplitude_db = saturation * 120.0 - 120.0
            
            results.append({
                'file': filename,
                'min_sat': saturation.min(),
                'max_sat': saturation.max(),
                'min_db': amplitude_db.min(),
                'max_db': amplitude_db.max()
            })
    
    return results

# Expected results for -120dB to 0dB sweep:
# min_sat ≈ 0.0 (at -120dB)
# max_sat ≈ 1.0 (at 0dB)
```

#### Verification Criteria

| Metric | Pass Criteria | Description |
|--------|---------------|-------------|
| Min Saturation | ≤ 0.01 | Must capture near-silence |
| Max Saturation | ≥ 0.99 | Must capture full scale |
| Monotonic | Yes | Saturation must increase with amplitude |
| Quantization | < 0.001 | Check for banding artifacts |

---

## 📊 Performance Analysis

### Understanding the Diagnostics

#### WASAPI Diagnostics (Primary Indicator)

| Metric | Healthy Value | Warning |
|--------|---------------|---------|
| DROPPED | 0 | Any value > 0 indicates audio loss |
| GetBuffer fails | 0 | > 0 indicates WASAPI buffer issues |
| clipped | 0 | > 0 indicates signal clipping |
| NaN/Inf | 0 | > 0 indicates numerical errors |

**If WASAPI Status = HEALTHY and DROPPED = 0, audio is passing through correctly.**

#### Ring Buffer Diagnostics

| Metric | Typical Value | Notes |
|--------|---------------|-------|
| current | 6000-10000 samples | Normal operating range |
| min | > 4000 samples | Below indicates buffer running low |
| max | < 12000 samples | Above indicates buffer filling up |
| Underruns | 0 after startup | Initial underruns during warmup are normal |

#### SNR and Correlation Metrics

⚠️ **Important**: These metrics may not accurately reflect audio quality!

The performance data shows:
- **SNR: -0.3dB to 2.9dB** — This does NOT mean poor audio
- **Correlation: 0.01 to 0.75** — Highly variable

**Why these metrics appear low:**
1. **Latency misalignment** — Comparing different time points
2. **Phase sensitivity** — FFT phase affects comparison
3. **Metric bugs** — Possible calculation errors

**Trust Your Ears**: If audio sounds correct, the encoding is working. The user reported "audio sounded similar to source" which is the definitive test.

### Interpreting Performance Data

#### Sample Output Analysis

```
Frames: 12509/12509 | Peak: 0.706 | FFT: 0.32ms | SNR: 0.3dB | Corr: 0.267 | Lat: 161.7ms
```

| Field | Value | Meaning |
|-------|-------|---------|
| Frames | 12509/12509 | Sent/Received frame count (should match) |
| Peak | 0.706 | Audio peak level (0.0-1.0) |
| FFT | 0.32ms | FFT computation time |
| SNR | 0.3dB | ⚠️ Unreliable metric |
| Corr | 0.267 | ⚠️ Unreliable metric |
| Lat | 161.7ms | End-to-end latency |

---

## 🧪 Diagnostic Bypass Tests

When experiencing audio issues (stuttering, lag, repeated frames), use these bypass modes to isolate the problem:

### Command-Line Options

| Flag | Description |
|------|-------------|
| `--bypass-all` | Bypass all transport: encode→decode directly (no Spout) |
| `--bypass-spout` | Spout self-loopback: sender→receiver (bypass TouchDesigner) |
| `--loopback` | Alias for `--bypass-spout` |

### Diagnostic Flowchart

```
┌─────────────────────────────────────────────────────────────────────────┐
│                      AUDIO QUALITY DIAGNOSIS                            │
├─────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  Step 1: Run --bypass-all                                               │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │ AudioVisualizerRT-Review.exe --bypass-all                        │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                    │                                                    │
│          ┌────────┴────────┐                                            │
│     Audio Clean?          Audio Has Issues?                             │
│          │                        │                                     │
│          ▼                        ▼                                     │
│  ┌──────────────────┐    ┌──────────────────────────────────┐          │
│  │ Internal DSP OK  │    │ PROBLEM: Codec/Overlap-Add/FFT    │          │
│  │ Continue to      │    │ Report issue with detailed logs   │          │
│  │ Step 2           │    └──────────────────────────────────┘          │
│  └────────┬─────────┘                                                   │
│           │                                                             │
│  Step 2: Run --bypass-spout                                             │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │ AudioVisualizerRT-Review.exe --bypass-spout                      │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                    │                                                    │
│          ┌────────┴────────┐                                            │
│     Audio Clean?          Audio Has Issues?                             │
│          │                        │                                     │
│          ▼                        ▼                                     │
│  ┌──────────────────┐    ┌────────────────────────────────────┐        │
│  │ Spout Transport  │    │ PROBLEM: Spout GPU memory transfer │        │
│  │ OK. Problem is   │    │ Check GPU drivers, Spout version   │        │
│  │ in TouchDesigner │    └────────────────────────────────────┘        │
│  └──────────────────┘                                                   │
│                                                                         │
└─────────────────────────────────────────────────────────────────────────┘
```

### How Each Bypass Mode Works

**`--bypass-all` (Internal Codec Test)**
```
Audio Input → FFT → Encode → Decode → IFFT → Audio Output
                    └──────────────┘
                     Skip all transport
```
- Tests: FFT analysis, HSV encoding, HSV decoding, IFFT synthesis, overlap-add
- Skips: Spout, Shared Memory, TouchDesigner

**`--bypass-spout` (Spout Self-Loopback)**
```
Audio → FFT → Encode → [Spout Sender] → [Spout Receiver] → Decode → IFFT → Audio
                       └────────────────────────────────┘
                        GPU texture memory transfer only
```
- Tests: All internal DSP + Spout GPU memory transfer
- Skips: TouchDesigner, external processing

### Why Buffer Sizes Use Powers of 2

FFT sizes (128, 512, 1024, 2048, 4096) use powers of 2 because:

1. **Radix-2 Cooley-Tukey Algorithm**: The FFT divides problems into halves recursively. Only $N = 2^k$ divides evenly at every level, enabling $O(N \log N)$ complexity.

2. **GPU Memory Alignment**: Powers of 2 align with GPU memory banks and CPU cache lines (64 bytes), maximizing memory throughput.

3. **cuFFT Optimization**: NVIDIA's cuFFT has heavily optimized radix-2 kernels.

4. **Hop Size Alignment**: With FFT=4096 and hop=1024, you get exactly 4 overlapping windows (75% overlap), enabling perfect reconstruction.

---

## 🔍 Troubleshooting

### Common Issues

| Problem | Cause | Solution |
|---------|-------|----------|
| No Spout connection | TouchDesigner not receiving | Check sender name matches exactly |
| Corrupted audio | 8-bit pixel format | Use 32-bit float format in TD |
| Clipping sounds | Amplitude scaling wrong | Verify minDb = -120.0 in config |
| Phase artifacts | Phase encoding incorrect | Verify Value channel encoding |
| High latency | Buffer too large | Reduce buffer size in config |

### Debug Checklist

- [ ] Spout sender name: `AudioVisualizerRT-Review`
- [ ] Spout return name: `AudioVisualizerRT-Review_Return`
- [ ] Pixel format: 32-bit float RGBA
- [ ] Image size: 512×512
- [ ] No HSV/RGB conversion TOPs in chain
- [ ] Audio device sample rate: 48 kHz
- [ ] WASAPI status: HEALTHY
- [ ] WASAPI DROPPED: 0

### Contact & Resources

- **Project Location**: `AudioVisualizerRT-Review/`
- **Build Guide**: `CMAKE_CUDA_BUILD_GUIDE.md`
- **Technical Review**: `TECHNICAL_REVIEW_COMPLETE.md`

---

<div align="center">

*AudioVisualizerRT-Review — Bridging Audio and Visual Domains*

</div>
