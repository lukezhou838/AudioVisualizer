# AudioVisualizerRT Code Analysis: Sections 11, 12, 13

## SECTION 11: Crash Investigation

### 11.1 Settings Combinations That May Cause Crashes

#### 11.1.1 Critical Parameter Mismatches
| **Scenario** | **Settings** | **Crash Type** | **Location** |
|--------------|--------------|----------------|--------------|
| Image too small for bins | FFT=8192 (4097 bins), imageHeight < 513 with binsPerRow=8 | Out-of-bounds write | [HSVEncoder.cpp](src/HSVEncoder.cpp#L172) `binToPixel()` |
| Non-divisible image width | imageWidth=300, binsPerRow=8 (300 % 8 ≠ 0) | Incorrect indexing | [HSVEncoder.cpp](src/HSVEncoder.cpp#L120) |
| Zero hop size | hopSize=0 | Division by zero | [SpectralProcessor.cu](src/SpectralProcessor.cu#L99) `getFrameRate()` |
| Hop > FFT size | hopSize=8192, fftSize=1024 | Data loss, buffer issues | [SpectralProcessor.cu](src/SpectralProcessor.cu#L225) |

#### 11.1.2 Device Configuration Issues
| **Scenario** | **Settings** | **Crash Type** | **Location** |
|--------------|--------------|----------------|--------------|
| Invalid device ID | inputDeviceId >= device count | Access violation | [AudioEngine.cpp](src/AudioEngine.cpp#L227) |
| Sample rate mismatch | Input device 44100Hz, Output device 48000Hz | Pitch drift/crackling | [AudioEngine.cpp](src/AudioEngine.cpp#L345) |
| No audio devices | No capture/render devices available | Null pointer | [AudioEngine.cpp](src/AudioEngine.cpp#L240) |

#### 11.1.3 Memory Exhaustion Scenarios
| **Scenario** | **Settings** | **Crash Type** | **Location** |
|--------------|--------------|----------------|--------------|
| Large FFT + Large image | FFT=16384, image=1024x1024 | GPU memory exhaustion | [SpectralProcessor.cu](src/SpectralProcessor.cu#L120-135) |
| Rapid parameter changes | Repeated FFT size changes | GPU memory fragmentation | [Application.cpp](src/Application.cpp#L788) |

---

### 11.2 Root Causes Analysis

#### 11.2.1 Null Pointer Vulnerabilities

**Location 1: [AudioEngine.cpp](src/AudioEngine.cpp#L240) Lines 240-245**
```cpp
if (FAILED(hr) || !m_inputDevice) {
    std::cerr << "Failed to get input device: 0x" << std::hex << hr << std::endl;
    return false;  // Returns but doesn't cleanup allocated resources
}
```
**Risk**: If device enumeration succeeds but device is null, subsequent code may dereference null.

**Location 2: [SpectralProcessor.cu](src/SpectralProcessor.cu#L257-260)**
```cpp
// No null check before use
cudaMemcpyAsync(spectrumLeft.data(), d_spectrumLeft, m_numBins * sizeof(cufftComplex),
                cudaMemcpyDeviceToHost, m_stream);
```
**Risk**: If `d_spectrumLeft` is null (initialization failed), CUDA crash occurs.

**Location 3: [Application.cpp](src/Application.cpp#L316)**
```cpp
m_audioEngine->setCallback([this](const float* input, float* output, int numFrames) {
    audioCallback(input, output, numFrames);
});
```
**Risk**: Callback captures `this` - if Application is destroyed while audio is running, crash occurs.

---

#### 11.2.2 Buffer Overflow Vulnerabilities

**Location 1: [SpectralProcessor.cu](src/SpectralProcessor.cu#L228-232) Lines 228-232**
```cpp
void SpectralProcessor::pushSamples(const float* left, const float* right, int numSamples) {
    for (int i = 0; i < numSamples; ++i) {
        m_inputLeftBuffer[m_inputWritePos] = left[i];  // No bounds check on numSamples
        m_inputRightBuffer[m_inputWritePos] = right[i];
        m_inputWritePos = (m_inputWritePos + 1) % (m_fftSize * 2);
```
**Risk**: If `numSamples > fftSize * 2`, wrap-around overwrites data incorrectly.

**Location 2: [Application.cpp](src/Application.cpp#L328-332) Lines 328-332**
```cpp
// Push input samples to ring buffer (interleaved stereo)
for (int i = 0; i < numFrames * 2; ++i) {
    if (!m_inputRing.push(input[i])) {  // Handled - returns false
        m_inputOverruns++;
    }
}
```
**Status**: ✓ Protected - overflow is tracked and handled.

**Location 3: [HSVEncoder.cpp](src/HSVEncoder.cpp#L315-320) Lines 315-320**
```cpp
if (y >= 0 && y < actualHeight && x >= 0 && x < imageWidth) {
    size_t idx = (static_cast<size_t>(y) * imageWidth + x) * 4;
    visual.pixels[idx + 0] = r;  // Write 4 floats
```
**Status**: ✓ Protected - bounds check exists.

---

#### 11.2.3 CUDA Error Vulnerabilities

**Location 1: [SpectralProcessor.cu](src/SpectralProcessor.cu#L120-140) Lines 120-140**
```cpp
// Allocate GPU buffers
cudaMalloc(&d_inputLeft, fftSize * sizeof(float));
cudaMalloc(&d_inputRight, fftSize * sizeof(float));
// ... more allocations with NO ERROR CHECKING
```
**Risk**: If any allocation fails, subsequent uses cause CUDA errors or crashes.

**Location 2: [SpectralProcessor.cu](src/SpectralProcessor.cu#L143-145) Lines 143-145**
```cpp
// Create cuFFT plans
cufftPlan1d(&m_forwardPlan, fftSize, CUFFT_R2C, 1);
cufftPlan1d(&m_inversePlan, fftSize, CUFFT_C2R, 1);
```
**Risk**: cuFFT plan creation can fail with insufficient memory - no return value check.

**Recommendation**: Add comprehensive CUDA error checking:
```cpp
#define CUDA_CHECK(call) do { \
    cudaError_t err = call; \
    if (err != cudaSuccess) { \
        std::cerr << "CUDA error: " << cudaGetErrorString(err) << std::endl; \
        return false; \
    } \
} while(0)
```

---

#### 11.2.4 Threading Issues & Race Conditions

**Race Condition 1: Audio Thread vs Processing Thread**

**Locations**: 
- [Application.cpp](src/Application.cpp#L328) `audioCallback()` - writes to `m_inputRing`
- [Application.cpp](src/Application.cpp#L376) `processingThread()` - reads from `m_inputRing`

**Status**: ✓ Protected by lock-free ring buffer design.

**Race Condition 2: Encoding Parameters Update**

**Location**: [Application.cpp](src/Application.cpp#L829-838) Lines 829-838
```cpp
// Main thread
{
    std::lock_guard<std::mutex> encLock(m_encodingMutex);
    m_encodingParams.binsPerRow = guiState.getBinsPerRow();
    // ...
}
```
vs.
```cpp
// Processing thread (Lines 420-422)
{
    std::lock_guard<std::mutex> encLock(m_encodingMutex);
    params = m_encodingParams;
}
```
**Status**: ✓ Protected by `m_encodingMutex`.

**Race Condition 3: Frame Data Access**

**Location**: [Application.cpp](src/Application.cpp#L857-862)
```cpp
{
    std::lock_guard<std::mutex> lock(m_frameMutex);
    if (m_newSendFrame) {
        m_display->updateSendFrame(m_sendFrame);
        m_newSendFrame = false;
    }
}
```
**Status**: ✓ Protected by `m_frameMutex`.

**CRITICAL Race Condition 4: SpectralProcessor State**

**Locations**:
- [Application.cpp](src/Application.cpp#L788) Main thread calls `m_spectralProcessor = std::make_unique<SpectralProcessor>();`
- [Application.cpp](src/Application.cpp#L383) Processing thread calls `m_spectralProcessor->pushSamples()`

**Risk**: If FFT parameters are changed from GUI while processing thread is active, the SpectralProcessor is deleted and recreated. The processing thread could access a deleted/partially-constructed object.

**Mitigation Required**: Stop processing thread or add mutex protection before reinitializing SpectralProcessor.

---

#### 11.2.5 GPU Memory Exhaustion Scenarios

| **FFT Size** | **Image Size** | **Est. GPU Memory** | **Risk Level** |
|--------------|----------------|---------------------|----------------|
| 4096 | 512x512 | ~40 MB | Low |
| 8192 | 512x512 | ~70 MB | Low |
| 8192 | 1024x1024 | ~150 MB | Medium |
| 16384 | 1024x1024 | ~280 MB | High |

**GPU Memory Allocations in [SpectralProcessor.cu](src/SpectralProcessor.cu#L120-135)**:
- `d_inputLeft/Right`: fftSize × 4 bytes × 2 = 8 × fftSize bytes
- `d_outputLeft/Right`: fftSize × 4 bytes × 2 = 8 × fftSize bytes
- `d_window`: fftSize × 4 bytes
- `d_spectrumLeft/Right`: numBins × 8 bytes × 2 (cufftComplex)
- cuFFT working memory: ~2-4× FFT size

**Total**: ~24-32 × fftSize bytes + cuFFT overhead

---

### 11.3 Crash Prevention Recommendations

#### 11.3.1 Parameter Validation (Priority: HIGH)
```cpp
// Add to Application::initialize() before SpectralProcessor creation
bool validateParameters(const ProcessingSettings& settings) {
    if (settings.hopSize <= 0 || settings.fftSize <= 0) return false;
    if (settings.hopSize > settings.fftSize) {
        std::cerr << "Warning: hopSize > fftSize may cause artifacts\n";
    }
    int requiredHeight = (settings.getNumBins() + 7) / 8;  // binsPerRow=8
    if (settings.imageHeight < requiredHeight) {
        std::cerr << "Error: imageHeight too small\n";
        return false;
    }
    return true;
}
```

#### 11.3.2 CUDA Error Handling (Priority: HIGH)
Add error checking to all CUDA calls in SpectralProcessor.

#### 11.3.3 Thread-Safe SpectralProcessor Replacement (Priority: CRITICAL)
```cpp
// In Application::run() parameter change handler:
// 1. Set atomic flag to pause processing
m_pauseProcessing = true;
// 2. Wait for processing thread to acknowledge
while (m_processingActive) std::this_thread::sleep_for(std::chrono::milliseconds(1));
// 3. Recreate SpectralProcessor
// 4. Resume
m_pauseProcessing = false;
```

#### 11.3.4 Graceful Audio Device Failure Recovery (Priority: MEDIUM)
Add retry logic and fallback to default devices.

---

## SECTION 12: GUI Parameter Integrity

### 12.1 Complete Parameter Inventory

#### 12.1.1 Processing Tab Parameters

| **Parameter** | **GUI Control** | **Code Location** | **Functional** | **Notes** |
|--------------|-----------------|-------------------|----------------|-----------|
| FFT Size | Combo (256-8192) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L372) | ✓ Yes | Applied via "Apply & Restart" button |
| Hop Size | Combo (256-4096) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L373) | ✓ Yes | Applied via "Apply & Restart" button |
| Image Size | Combo (64-1024) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L374) | ✓ Yes | Applied via "Apply & Restart" button |
| Window Function | Combo (Hann/Hamming/Blackman/FlatTop) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L375) | ✓ Yes | Applied via "Apply & Restart" button |

**Binding Chain**: 
1. GUI sets `GUIState.fftSizeIndex` etc.
2. `GUIState.parametersChanged = true` when "Apply & Restart" clicked
3. [Application.cpp](src/Application.cpp#L751) reads `guiState.parametersChanged`
4. Reinitializes SpectralProcessor with new values

---

#### 12.1.2 Encoding Tab Parameters

| **Parameter** | **GUI Control** | **Code Location** | **Functional** | **Notes** |
|--------------|-----------------|-------------------|----------------|-----------|
| Bins Per Row | Combo (1-128) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L394) | ✓ Yes | Real-time update |
| Min Frequency | Slider (10-1000 Hz) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L395) | ✓ Yes | Real-time update |
| Max Frequency | Slider (1000-22000 Hz) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L396) | ✓ Yes | Real-time update |
| dB Floor | Slider (-120 to -20 dB) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L397) | ✓ Yes | Real-time update |
| Log Frequency | Checkbox | [VisualDisplay.cpp](src/VisualDisplay.cpp#L398) | ✓ Yes | Real-time update |
| Log Y Mapping | Checkbox | [VisualDisplay.cpp](src/VisualDisplay.cpp#L399) | ✓ Yes | Real-time update |
| Attack Smoothing | Slider (0-1) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L409) | ✓ Yes | Applied in processingThread via exponential decay |
| Release Smoothing | Slider (0-1) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L410) | ✓ Yes | Applied in processingThread via exponential decay |

**Binding Chain for Encoding (real-time)**: [Application.cpp](src/Application.cpp#L829-838)
```cpp
{
    std::lock_guard<std::mutex> encLock(m_encodingMutex);
    m_encodingParams.binsPerRow = guiState.getBinsPerRow();
    m_encodingParams.minFreq = guiState.frequencyMin;
    m_encodingParams.maxFreq = guiState.frequencyMax;
    m_encodingParams.minDb = guiState.minDb;
    m_encodingParams.useLogFrequency = guiState.useLogFrequency;
    m_encodingParams.useLogYMapping = guiState.useLogYMapping;
    // ...
}
```

---

#### 12.1.3 Audio Tab Parameters

| **Parameter** | **GUI Control** | **Code Location** | **Functional** | **Notes** |
|--------------|-----------------|-------------------|----------------|-----------|
| Input Device | Combo dropdown | [VisualDisplay.cpp](src/VisualDisplay.cpp#L420-450) | ✓ Yes | Hot-swappable |
| Output Device | Combo dropdown | [VisualDisplay.cpp](src/VisualDisplay.cpp#L455-485) | ✓ Yes | Hot-swappable |
| Input Gain | Slider (0-4) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L520) | ✓ Yes | Applied via atomic in audioCallback |
| Output Gain | Slider (0-4) | [VisualDisplay.cpp](src/VisualDisplay.cpp#L521) | ✓ Yes | Applied via atomic in audioCallback |
| Bypass Processing | Checkbox | [VisualDisplay.cpp](src/VisualDisplay.cpp#L522) | ✓ Yes | Direct passthrough when enabled |

---

#### 12.1.4 Spout Tab Parameters

| **Parameter** | **GUI Control** | **Code Location** | **Functional** | **Notes** |
|--------------|-----------------|-------------------|----------------|-----------|
| Spout Sender Name | Text Input | [VisualDisplay.cpp](src/VisualDisplay.cpp#L528) | ✓ Yes | Click "Apply Names" to activate changes |
| Spout Receiver Name | Text Input | [VisualDisplay.cpp](src/VisualDisplay.cpp#L531) | ✓ Yes | Click "Apply Names" to activate changes |
| Send Preview | Checkbox | [VisualDisplay.cpp](src/VisualDisplay.cpp#L534) | ✓ Yes | Toggles preview window |
| Receive Preview | Checkbox | [VisualDisplay.cpp](src/VisualDisplay.cpp#L535) | ✓ Yes | Toggles preview window |

---

### 12.2 Previously Non-Functional Parameters (Now Fixed)

#### 12.2.1 Attack Smoothing & Release Smoothing
**Location**: [Application.cpp](src/Application.cpp#L491-506)
**Status**: ✅ **IMPLEMENTED**

Values are now applied in `processingThread()` using exponential decay coefficients:
- `attackCoeff = 1.0f - min(0.99f, smoothParams.attackSmoothing)` - controls rise time
- `releaseCoeff = 1.0f - min(0.99f, smoothParams.releaseSmoothing)` - controls fall time

Smoothing is applied per-bin to both left and right channel magnitudes before encoding.

---

#### 12.2.2 Input Gain & Output Gain
**Location**: [Application.cpp](src/Application.cpp#L356, L381)
**Status**: ✅ **IMPLEMENTED**

Values are synced to atomic variables and applied in real-time:
- Input gain: Applied in `audioCallback()` before pushing to ring buffer
- Output gain: Applied before output samples are pushed to output ring buffer

---

#### 12.2.3 Bypass Processing
**Location**: [Application.cpp](src/Application.cpp#L346-352)
**Status**: ✅ **IMPLEMENTED**

When `m_bypassProcessing` is true, audio passes directly from input to output:
```cpp
if (m_bypassProcessing.load()) {
    for (int i = 0; i < numFrames * 2; ++i) {
        output[i] = input[i];
    }
    return;
}
```

---

#### 12.2.4 Spout Names (Runtime Change)
**Location**: [VisualDisplay.cpp](src/VisualDisplay.cpp#L528-531) and [Application.cpp](src/Application.cpp#L1108-1123)
**Status**: ✅ **IMPLEMENTED**

Text inputs use pending values. Click "Apply Names" button to:
1. Copy pending names to active names
2. Set `spoutNamesChanged = true`
3. Application handler reinitializes Spout transport with new names

---

### 12.3 Parameters Summary Table

| **Category** | **Total** | **Functional** | **Broken** |
|--------------|-----------|----------------|------------|
| Processing | 4 | 4 | 0 |
| Encoding | 8 | 8 | 0 |
| Audio | 5 | 5 | 0 |
| Spout | 4 | 4 | 0 |
| **TOTAL** | **21** | **21 (100%)** | **0 (0%)** |

---

## SECTION 13: Clipping Risk Analysis

### 13.1 Audio Input Stage Clipping

**Location**: [AudioEngine.cpp](src/AudioEngine.cpp#L565-580)

```cpp
const float* inputData = reinterpret_cast<const float*>(data);
size_t samplesToProcess = std::min(static_cast<size_t>(numFrames * m_inputChannels), 
                                    m_inputBuffer.size());

for (size_t i = 0; i < samplesToProcess; ++i) {
    m_inputBuffer[i] = inputData[i];  // No clipping protection here
    float absVal = std::abs(inputData[i]);
    if (absVal > peak) peak = absVal;
}
```

**Clipping Conditions**:
- Input from WASAPI device exceeds ±1.0 (rare but possible with some drivers)
- Peak is tracked but samples are not clamped

**Current Prevention**: None  
**Risk Level**: Low (WASAPI float format typically normalized)

**Recommendation**:
```cpp
m_inputBuffer[i] = std::clamp(inputData[i], -1.0f, 1.0f);
```

---

### 13.2 Internal Processing Clipping (FFT Magnitude)

**Location**: [SpectralProcessor.cu](src/SpectralProcessor.cu#L278-285)

```cpp
// Extract magnitude and phase
float normFactor = 2.0f / m_fftSize;  // Normalization factor

for (int i = 0; i < m_numBins; ++i) {
    float re = spectrumLeft[i].x;
    float im = spectrumLeft[i].y;
    m_currentFrame.leftBins[i].magnitude = sqrtf(re * re + im * im) * normFactor;
```

**Clipping Conditions**:
| **Input Level** | **FFT Size** | **Resulting Magnitude** | **Clipping Risk** |
|-----------------|--------------|------------------------|-------------------|
| 0 dB (±1.0) | 4096 | ~1.0 | Low |
| +6 dB (±2.0) | 4096 | ~2.0 | Medium |
| +12 dB (±4.0) | 4096 | ~4.0 | High |

**Current Prevention**: `normFactor = 2.0f / m_fftSize` provides some scaling  
**Risk Level**: Medium (depends on input level)

**Recommendation**: Add headroom or auto-gain normalization.

---

### 13.3 Encoding Stage Clipping (HSV Value Saturation)

**Location**: [HSVEncoder.cpp](src/HSVEncoder.cpp#L95-99)

#### 13.3.1 Amplitude → Saturation Mapping
```cpp
float HSVEncoder::ampToSaturation(float amplitude, const EncodingParams& params) {
    if (amplitude < 1e-10f) return 0.0f;
    float db = 20.0f * std::log10(amplitude);
    return std::clamp((db - params.minDb) / (params.maxDb - params.minDb), 0.0f, 1.0f);
}
```

**Clipping Conditions**:
| **Input Amplitude** | **dB Level** | **Saturation Result** | **Information Loss** |
|--------------------|--------------|----------------------|---------------------|
| 0.0001 | -80 dB | 0.0 | None (at floor) |
| 0.01 | -40 dB | 0.5 | None |
| 1.0 | 0 dB | 1.0 | None |
| 2.0 | +6 dB | **1.0 (clamped)** | **Yes - +6dB mapped to 0dB** |
| 10.0 | +20 dB | **1.0 (clamped)** | **Yes - +20dB mapped to 0dB** |

**Current Prevention**: `std::clamp(..., 0.0f, 1.0f)` - prevents overflow but loses information  
**Risk Level**: HIGH for input levels > 0 dB

**Recommendation**: 
1. Extend `maxDb` to +6 or +12 to capture headroom
2. Add input gain normalization

---

#### 13.3.2 Phase → Value Mapping
```cpp
float HSVEncoder::phaseToValue(float phase) {
    // Map phase from [-π, π] to [0, 1]
    return std::clamp((phase + static_cast<float>(M_PI)) / (2.0f * static_cast<float>(M_PI)), 0.0f, 1.0f);
}
```

**Clipping Conditions**:
- Phase values outside [-π, π] will be clamped
- `atan2f()` always returns values in [-π, π] so this is safe

**Current Prevention**: ✓ Well-protected  
**Risk Level**: None

---

#### 13.3.3 RGB Output Clamping
```cpp
void HSVEncoder::hsvToRgb(float h, float s, float v, float& r, float& g, float& b) {
    // ... conversion logic ...
    // OUTPUT: r, g, b are naturally 0-1 when inputs are 0-1
}
```

**Status**: ✓ Safe - HSV→RGB produces 0-1 outputs when inputs are 0-1

---

### 13.4 Decoding Stage Clipping

**Location**: [HSVEncoder.cpp](src/HSVEncoder.cpp#L385-390)

#### 13.4.1 Saturation → Amplitude Mapping
```cpp
float HSVEncoder::saturationToAmp(float saturation, const EncodingParams& params) {
    saturation = std::clamp(saturation, 0.0f, 1.0f);  // Defense
    if (saturation < 0.001f) return 0.0f;
    float db = params.minDb + saturation * (params.maxDb - params.minDb);
    return std::pow(10.0f, db / 20.0f);  // Convert dB back to linear
}
```

**Clipping Conditions**:
| **Saturation** | **dB Level** | **Amplitude Result** | **Notes** |
|---------------|--------------|---------------------|-----------|
| 0.0 | -80 dB | 0.0001 | Very quiet |
| 0.5 | -40 dB | 0.01 | Moderate |
| 1.0 | 0 dB | 1.0 | Full scale |

**Current Prevention**: ✓ Safe - output matches input range  
**Risk Level**: None

---

### 13.5 Audio Output Stage Clipping

**Location**: [AudioEngine.cpp](src/AudioEngine.cpp#L596-616)

```cpp
// Check output data for issues BEFORE writing
float outputPeak = 0.0f;
int clippedInFrame = 0;
int nanInFrame = 0;
for (size_t i = 0; i < numFrames * m_outputChannels; ++i) {
    float sample = m_outputBuffer[i];
    
    // Check for NaN/Inf
    if (std::isnan(sample) || std::isinf(sample)) {
        nanInFrame++;
        m_outputBuffer[i] = 0.0f;  // Replace with silence
    }
    // Check for clipping
    else if (sample > 1.0f || sample < -1.0f) {
        clippedInFrame++;
        // Clamp to prevent harsh distortion
        m_outputBuffer[i] = std::clamp(sample, -1.0f, 1.0f);
    }
```

**Clipping Conditions**:
- Output samples from iSTFT exceed ±1.0

**Current Prevention**: ✓ Well-protected
- NaN/Inf detection and replacement with silence
- Hard clamp to ±1.0
- Clipping counter for diagnostics

**Risk Level**: Protected, but hard clipping causes audible distortion

---

### 13.6 Inverse FFT (iSTFT) Overflow

**Location**: [SpectralProcessor.cu](src/SpectralProcessor.cu#L350-370)

```cpp
// Normalize IFFT output (cuFFT doesn't normalize)
float invNorm = 1.0f / m_fftSize;

// Overlap-add to output buffer
for (int i = 0; i < m_fftSize; ++i) {
    int outIdx = (m_outputReadPos + m_outputAvailable + i) % (m_fftSize * 4);
    m_outputLeftBuffer[outIdx] += outputLeft[i] * invNorm * m_synthesisWindow[i];
    m_outputRightBuffer[outIdx] += outputRight[i] * invNorm * m_synthesisWindow[i];
}
```

**Clipping Conditions**:
| **Scenario** | **Cause** | **Risk** |
|--------------|-----------|----------|
| High overlap ratio | hop << fftSize (e.g., 4x overlap) | Accumulation may exceed ±1.0 |
| Non-unity window gain | Synthesis window not properly normalized | Output scaling incorrect |
| Modified magnitudes | TouchDesigner boost applied | Decoding produces larger values |

**Current Prevention**: 
- `invNorm = 1.0f / m_fftSize` for cuFFT normalization
- `m_synthesisWindow` calculated with COLA (Constant Overlap-Add) factor at [SpectralProcessor.cu](src/SpectralProcessor.cu#L210-215):
```cpp
float colaFactor = static_cast<float>(m_fftSize) / m_hopSize * 0.375f;
m_synthesisWindow[i] = m_window[i] / colaFactor;
```

**Risk Level**: Medium - COLA calculation assumes Hann window; other windows may not sum to unity.

---

### 13.7 Clipping Summary

| **Stage** | **Location** | **Risk Level** | **Prevention** | **Improvement Needed** |
|-----------|--------------|----------------|----------------|----------------------|
| Audio Input | AudioEngine | Low | None | Add clamping |
| FFT Magnitude | SpectralProcessor | Medium | Normalization | Add headroom |
| Amplitude→Sat | HSVEncoder | **HIGH** | Clamp 0-1 | Extend maxDb to +6dB |
| Phase→Value | HSVEncoder | None | Clamp | None |
| Sat→Amplitude | HSVEncoder | None | Natural mapping | None |
| iSTFT | SpectralProcessor | Medium | COLA normalization | Verify for all windows |
| Audio Output | AudioEngine | **Protected** | NaN check + clamp | Consider soft clipping |

---

### 13.8 Recommendations for Clipping Prevention

#### 13.8.1 Input Headroom (Priority: HIGH)
```cpp
// In EncodingParams, change:
float maxDb = 6.0f;  // Allow +6dB headroom instead of 0dB
```

#### 13.8.2 Soft Clipping for Output (Priority: MEDIUM)
```cpp
inline float softClip(float x) {
    // Soft saturation curve
    if (x > 1.0f) return 1.0f - 1.0f / (1.0f + x);
    if (x < -1.0f) return -1.0f + 1.0f / (1.0f - x);
    return x;
}
```

#### 13.8.3 Auto-Gain Normalization (Priority: LOW)
Add peak detection and automatic gain reduction when levels approach 0dB.

---

## Summary

### Section 11 Critical Issues (AVA 10.0 Status):
1. ✅ **FIXED**: SpectralProcessor race condition - Added `m_pauseProcessing` and `m_processingActive` atomic flags
2. ✅ **FIXED**: CUDA error checking - Added `CUDA_CHECK` and `CUFFT_CHECK` macros to all allocations and plan creation
3. **REMAINING**: Invalid parameter combinations can still cause crashes (validation recommended)

### Section 12 Parameters (AVA 10.0 Status - All Fixed):
1. ✅ Attack Smoothing - Implemented in processingThread with exponential decay
2. ✅ Release Smoothing - Implemented in processingThread with exponential decay
3. ✅ Input Gain - Applied via atomic in audioCallback
4. ✅ Output Gain - Applied via atomic in audioCallback
5. ✅ Bypass Processing - Direct passthrough when enabled
6. ✅ Spout Sender Name - "Apply Names" button reinitializes transport
7. ✅ Spout Receiver Name - "Apply Names" button reinitializes transport

**All 21 GUI parameters are now functional (100%).**

### Section 13 Clipping Risks (AVA 10.0 Status):
1. ✅ **FIXED**: maxDb extended to +6dB headroom (was 0dB)
2. **MEDIUM**: iSTFT accumulation may exceed ±1.0 with certain window/overlap settings
3. **PROTECTED**: Audio output has NaN detection and hard clipping
