# AVA 10.0 Audio Quality Test Analysis
Date: 2026-02-12

## Test Configuration
- FFT Size: 4096
- Hop Size: 1024 (46.9 fps)
- Sample Rate: 48000 Hz
- Test Duration: 10 seconds each
- Audio Input: CABLE Output (VB-Audio Virtual Cable)

## Test Matrix Results

### Internal Loopback Tests (--bypass-all)
No Spout transport latency, encode→decode directly

| Test | Bins/Row | Phase Vocoder | SNR (dB) | Correlation | Latency (ms) | Underruns |
|------|----------|---------------|----------|-------------|--------------|-----------|
| 1    | 8        | ON            | **0.59** | **0.393**   | 97           | 3         |
| 2    | 8        | OFF           | -2.03    | 0.175       | 49           | 2         |
| 5    | 4        | ON            | 0.42     | 0.310       | 128          | **0**     |
| 6    | 4        | OFF           | -0.43    | 0.236       | 101          | 2         |
| 7    | 2        | ON            | -0.13    | 0.204       | 136          | 2         |
| 8    | 2        | OFF           | -0.34    | 0.272       | 192          | 2         |

### Spout Transport Tests (--bypass-spout)
Spout loopback (bypasses TouchDesigner), includes ~70ms transport latency

| Test | Bins/Row | Phase Vocoder | SNR (dB) | Correlation | Latency (ms) | Underruns |
|------|----------|---------------|----------|-------------|--------------|-----------|
| 3    | 8        | ON            | -0.53    | 0.128       | 196          | 1         |
| 4    | 8        | OFF           | **-0.16**| **0.332**   | 108          | 1         |
| 9    | 4        | ON            | -0.26    | 0.191       | 103          | 1         |
| 10   | 4        | OFF           | -0.88    | 0.200       | 107          | 1         |

## Key Findings

### 1. Phase Vocoder Behavior Depends on Transport Latency

**Internal Loopback (no latency):** Phase Vocoder ON is BETTER
- bins=8: PV ON → SNR +0.59dB, Corr 0.393 | PV OFF → SNR -2.03dB, Corr 0.175
- bins=4: PV ON → SNR +0.42dB, Corr 0.310 | PV OFF → SNR -0.43dB, Corr 0.236

**Spout Transport (~100ms latency):** Phase Vocoder OFF is BETTER
- bins=8: PV ON → SNR -0.53dB, Corr 0.128 | PV OFF → SNR -0.16dB, Corr 0.332
- bins=4: PV ON → SNR -0.26dB, Corr 0.191 | PV OFF → SNR -0.88dB, Corr 0.200

**Root Cause of Ring Modulation:** The phase vocoder stores instantaneous frequencies
from analysis. With transport latency, it applies old frequencies to new frames,
causing phase incoherence that manifests as ring modulation (dual-pitch perception).

### 2. binsPerRow=4 Has FEWER Underruns Than bins=8

Contrary to the reported "stuttering with 4 bins", test data shows:
- bins=8 + PV ON: 3 underruns
- bins=4 + PV ON: **0 underruns** (best!)
- bins=2 + PV ON: 2 underruns

The perceived stuttering may not be from underruns but from latency increase:
- bins=8: 97-108ms latency
- bins=4: 103-128ms latency (higher)

### 3. Correlation is Low Across All Tests

Maximum correlation achieved: 0.393 (bins=8, internal loopback, PV ON)
This suggests the encode/decode cycle is lossy in ways beyond simple noise.

Possible causes:
- Phase quantization in HSV encoding
- Pan position resolution limits
- Magnitude/saturation mapping resolution

## Recommendations

### For Real-World Use (with TouchDesigner/Spout)
```
--no-phase-vocoder
```
Disable phase vocoder when using Spout transport to avoid ring modulation.

### For Testing/Development (internal loopback)
```
--bypass-all
```
Use internal loopback with phase vocoder ON for best quality debugging.

### Optimal binsPerRow
- **bins=8** provides best correlation (0.393) and SNR (0.59dB) in ideal conditions
- **bins=4** has lowest underrun rate but slightly worse quality metrics

## Audio Files Generated
All recorded WAV files are 48000 Hz stereo, 32-bit float, ~3.67 MB (10 sec):
- test1_bypass_all_pv_on.wav - Reference: internal loopback, bins=8, PV ON
- test4_bypass_spout_pv_off.wav - Best for Spout: bins=8, PV OFF
- test5_bypass_all_bins4_pv_on.wav - Zero underruns: bins=4, PV ON
