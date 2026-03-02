# AudioVisualizerRT-Review Implementation Plan

**Generated:** February 11, 2026  
**Status:** Comprehensive plan for completing remaining features

---

## Table of Contents
1. [Critical Fixes (Priority 1)](#1-critical-fixes-priority-1)
2. [GUI Features (Priority 2)](#2-gui-features-priority-2)
3. [Audio Headroom Handling (Priority 3)](#3-audio-headroom-handling-priority-3)
4. [Testing Infrastructure (Priority 4)](#4-testing-infrastructure-priority-4)
5. [Documentation Updates (Priority 5)](#5-documentation-updates-priority-5)
6. [Timeline Summary](#timeline-summary)

---

## 1. Critical Fixes (Priority 1)

### 1.1 SpectralProcessor Race Condition Fix

**Problem:** Main thread can replace `m_spectralProcessor` while processing thread is using it.

**Files to modify:**
- [src/Application.h](src/Application.h)
- [src/Application.cpp](src/Application.cpp)

**Implementation:**
```cpp
// In Application.h, add:
std::atomic<bool> m_pauseProcessing{false};
std::atomic<bool> m_processingActive{false};
std::mutex m_spectralProcessorMutex;

// In Application.cpp processingThread(), wrap the main loop:
void Application::processingThread() {
    while (!m_shouldStop) {
        // Check if we should pause for parameter changes
        if (m_pauseProcessing.load(std::memory_order_acquire)) {
            m_processingActive.store(false, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        m_processingActive.store(true, std::memory_order_release);
        
        // ... existing processing code ...
    }
    m_processingActive.store(false, std::memory_order_release);
}

// In Application.cpp run(), before SpectralProcessor recreation:
// Around lines 978, 1034
m_pauseProcessing.store(true, std::memory_order_release);
while (m_processingActive.load(std::memory_order_acquire)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

// Recreate SpectralProcessor...
m_spectralProcessor = std::make_unique<SpectralProcessor>();
// ...

m_pauseProcessing.store(false, std::memory_order_release);
```

**Estimated time:** 1-2 hours

---

### 1.2 CUDA Error Checking

**Problem:** No error checking on GPU allocations and cuFFT calls.

**Files to modify:**
- [src/SpectralProcessor.cu](src/SpectralProcessor.cu)

**Implementation:**
```cpp
// Add at top of file:
#define CUDA_CHECK(call) do { \
    cudaError_t err = (call); \
    if (err != cudaSuccess) { \
        std::cerr << "CUDA error at " << __FILE__ << ":" << __LINE__ \
                  << " - " << cudaGetErrorString(err) << std::endl; \
        return false; \
    } \
} while(0)

#define CUFFT_CHECK(call) do { \
    cufftResult err = (call); \
    if (err != CUFFT_SUCCESS) { \
        std::cerr << "cuFFT error at " << __FILE__ << ":" << __LINE__ \
                  << " - error code " << err << std::endl; \
        return false; \
    } \
} while(0)

// In initialize(), replace raw calls:
// OLD: cudaMalloc(&d_inputLeft, fftSize * sizeof(float));
// NEW:
CUDA_CHECK(cudaMalloc(&d_inputLeft, fftSize * sizeof(float)));
CUDA_CHECK(cudaMalloc(&d_inputRight, fftSize * sizeof(float)));
CUDA_CHECK(cudaMalloc(&d_outputLeft, fftSize * sizeof(float)));
CUDA_CHECK(cudaMalloc(&d_outputRight, fftSize * sizeof(float)));
CUDA_CHECK(cudaMalloc(&d_window, fftSize * sizeof(float)));
CUDA_CHECK(cudaMalloc(&d_spectrumLeft, m_numBins * sizeof(cufftComplex)));
CUDA_CHECK(cudaMalloc(&d_spectrumRight, m_numBins * sizeof(cufftComplex)));

CUFFT_CHECK(cufftPlan1d(&m_forwardPlan, fftSize, CUFFT_R2C, 1));
CUFFT_CHECK(cufftPlan1d(&m_inversePlan, fftSize, CUFFT_C2R, 1));
```

**Estimated time:** 1 hour

---

## 2. GUI Features (Priority 2)

### 2.1 Spout Name Runtime Change

**Problem:** Text inputs allow editing but changes don't apply.

**Files to modify:**
- [src/VisualDisplay.h](src/VisualDisplay.h)
- [src/VisualDisplay.cpp](src/VisualDisplay.cpp)
- [src/Application.cpp](src/Application.cpp)

**Implementation:**
```cpp
// In VisualDisplay.h GUIState, add:
bool spoutNamesChanged = false;
char pendingSpoutSendName[64] = "AudioVisualizerRT-Review";
char pendingSpoutReceiveName[64] = "AudioVisualizerRT-Review_Return";

// In VisualDisplay.cpp Spout Tab, add Apply button:
// Around line 948
ImGui::Text("Sender:");
ImGui::InputText("##send", m_guiState.pendingSpoutSendName, sizeof(m_guiState.pendingSpoutSendName));

ImGui::Text("Receiver:");
ImGui::InputText("##recv", m_guiState.pendingSpoutReceiveName, sizeof(m_guiState.pendingSpoutReceiveName));

ImGui::Separator();
if (ImGui::Button("Apply Spout Names")) {
    // Copy pending to active
    strncpy(m_guiState.spoutSendName, m_guiState.pendingSpoutSendName, 
            sizeof(m_guiState.spoutSendName));
    strncpy(m_guiState.spoutReceiveName, m_guiState.pendingSpoutReceiveName,
            sizeof(m_guiState.spoutReceiveName));
    m_guiState.spoutNamesChanged = true;
}
ImGui::SameLine();
ImGui::TextDisabled("(?)");
if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Applies new Spout names.\nRequires reinitializing transport.");
}

// In Application.cpp run(), handle the change:
if (guiState.spoutNamesChanged) {
    guiState.spoutNamesChanged = false;
    
    // Reinitialize Spout transport
    if (m_spoutTransport) {
        m_spoutTransport->shutdown();
        m_spoutTransport->initializeSender(guiState.spoutSendName, 
                                            m_settings.imageWidth, m_settings.imageHeight);
        m_spoutTransport->initializeReceiver(guiState.spoutReceiveName);
        std::cout << "Spout reinitialized: Send=" << guiState.spoutSendName 
                  << " Recv=" << guiState.spoutReceiveName << "\n";
    }
}
```

**Estimated time:** 2 hours

---

### 2.2 DPI-Aware GUI Scaling

**Problem:** GUI doesn't scale properly with window resize.

**Files to modify:**
- [src/VisualDisplay.cpp](src/VisualDisplay.cpp)

**Implementation:**
```cpp
// In VisualDisplay::render(), at start:
void VisualDisplay::render() {
    // Get current window DPI scale
    float dpiScale = 1.0f;
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (monitor) {
        float xscale, yscale;
        glfwGetMonitorContentScale(monitor, &xscale, &yscale);
        dpiScale = std::max(xscale, yscale);
    }
    
    // Apply combined scale
    float effectiveScale = m_guiState.uiScale * dpiScale;
    if (m_guiState.autoScaleWithWindow) {
        int windowWidth, windowHeight;
        glfwGetWindowSize(m_window, &windowWidth, &windowHeight);
        float windowScale = std::min(windowWidth / 1280.0f, windowHeight / 720.0f);
        effectiveScale *= windowScale;
    }
    
    // Rebuild font atlas if scale changed significantly
    if (std::abs(effectiveScale - m_lastEffectiveScale) > 0.05f) {
        rebuildFontAtlas(effectiveScale);
        m_lastEffectiveScale = effectiveScale;
    }
    
    ImGui::GetStyle().ScaleAllSizes(effectiveScale / m_currentStyleScale);
    m_currentStyleScale = effectiveScale;
    
    // ... rest of render
}

// Add helper method:
void VisualDisplay::rebuildFontAtlas(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    
    float fontSize = 15.0f * scale;
    io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", fontSize);
    
    // Rebuild texture
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    // ... upload to GPU
}
```

**Estimated time:** 4-6 hours

---

## 3. Audio Headroom Handling (Priority 3)

### 3.1 Three-Tier Amplitude Handling

**Proposed scheme (if this was your lost conversation's decision):**

| Range | Handling | Saturation Output |
|-------|----------|-------------------|
| -120dB to 0dB | Linear mapping | 0.0 to 0.833 (5/6) |
| 0dB to +6dB | Compressed mapping | 0.833 to 1.0 |
| Above +6dB | Hard clamp | 1.0 |

**Files to modify:**
- [src/HSVEncoder.h](src/HSVEncoder.h)
- [src/HSVEncoder.cpp](src/HSVEncoder.cpp)

**Implementation:**
```cpp
// In HSVEncoder.h EncodingParams:
struct EncodingParams {
    // ... existing ...
    float maxDb = 0.0f;           // End of linear range
    float headroomDb = 6.0f;      // Soft compression ceiling
    bool useThreeTierMapping = true;  // Enable new scheme
};

// In HSVEncoder.cpp ampToSaturation:
float HSVEncoder::ampToSaturation(float amplitude, const EncodingParams& params) {
    if (amplitude < 1e-10f) return 0.0f;
    float db = 20.0f * std::log10(amplitude);
    
    if (!params.useThreeTierMapping) {
        // Legacy: simple linear clamp
        return std::clamp((db - params.minDb) / (params.maxDb - params.minDb), 0.0f, 1.0f);
    }
    
    // Three-tier handling:
    // Tier 1: -120dB to 0dB → saturation 0.0 to 0.833 (linear)
    // Tier 2: 0dB to +6dB → saturation 0.833 to 1.0 (compressed)
    // Tier 3: Above +6dB → clamp to 1.0
    
    constexpr float linearEnd = 5.0f / 6.0f;  // ~0.833
    
    if (db <= params.maxDb) {
        // Tier 1: Linear range
        float normalizedDb = (db - params.minDb) / (params.maxDb - params.minDb);
        return std::clamp(normalizedDb * linearEnd, 0.0f, linearEnd);
    } else if (db <= params.maxDb + params.headroomDb) {
        // Tier 2: Headroom compression (soft knee)
        float headroomFraction = (db - params.maxDb) / params.headroomDb;
        // Use tanh for smooth compression
        float compressed = linearEnd + (1.0f - linearEnd) * std::tanh(headroomFraction * 2.0f);
        return std::clamp(compressed, linearEnd, 1.0f);
    } else {
        // Tier 3: Hard clip
        return 1.0f;
    }
}

// Matching decode:
float HSVEncoder::saturationToAmp(float saturation, const EncodingParams& params) {
    saturation = std::clamp(saturation, 0.0f, 1.0f);
    if (saturation < 0.001f) return 0.0f;
    
    if (!params.useThreeTierMapping) {
        float db = params.minDb + saturation * (params.maxDb - params.minDb);
        return std::pow(10.0f, db / 20.0f);
    }
    
    constexpr float linearEnd = 5.0f / 6.0f;
    
    if (saturation <= linearEnd) {
        // Tier 1: Linear range
        float dbFraction = saturation / linearEnd;
        float db = params.minDb + dbFraction * (params.maxDb - params.minDb);
        return std::pow(10.0f, db / 20.0f);
    } else {
        // Tier 2: Headroom (inverse tanh)
        float compressedFraction = (saturation - linearEnd) / (1.0f - linearEnd);
        // Inverse tanh: atanh(x) = 0.5 * ln((1+x)/(1-x))
        float headroomFraction = std::atanh(std::min(0.99f, compressedFraction)) / 2.0f;
        float db = params.maxDb + headroomFraction * params.headroomDb;
        return std::pow(10.0f, db / 20.0f);
    }
}
```

**Estimated time:** 3-4 hours

---

### 3.2 Alternative: Simple maxDb Extension

**If you prefer simpler implementation:**

```cpp
// In HSVEncoder.h:
float maxDb = 6.0f;  // Changed from 0.0f

// No other changes needed - linear mapping extends to +6dB
```

**Estimated time:** 5 minutes

---

### 3.3 Remove/Toggle Soft Limiter (Output Stage)

**Problem:** The soft limiter at 80% threshold applies tanh compression to output audio, masking true signal levels from visual analysis. User prefers to handle limiting visually in TouchDesigner.

**Current behavior** ([SpectralProcessor.cu#L394-406](src/SpectralProcessor.cu#L394-406)):
- Below 80%: transparent pass-through
- 80-100%: tanh compression (softer transients)
- Above 100%: heavy saturation

**Files to modify:**
- [src/SpectralProcessor.h](src/SpectralProcessor.h)
- [src/SpectralProcessor.cu](src/SpectralProcessor.cu)
- [src/VisualDisplay.cpp](src/VisualDisplay.cpp) (optional: GUI toggle)

**Implementation Option A: Remove entirely**
```cpp
// In SpectralProcessor.cu popSamples(), replace soft limiter with simple pass-through:
int SpectralProcessor::popSamples(float* left, float* right, int maxSamples) {
    int samplesToReturn = std::min(maxSamples, m_outputAvailable);
    
    for (int i = 0; i < samplesToReturn; ++i) {
        // Direct pass-through - no soft limiting
        left[i] = m_outputLeftBuffer[m_outputReadPos];
        right[i] = m_outputRightBuffer[m_outputReadPos];
        
        // Clear the buffer position for next overlap-add
        m_outputLeftBuffer[m_outputReadPos] = 0.0f;
        m_outputRightBuffer[m_outputReadPos] = 0.0f;
        
        m_outputReadPos = (m_outputReadPos + 1) % (m_fftSize * 4);
    }
    
    m_outputAvailable -= samplesToReturn;
    return samplesToReturn;
}
```

**Implementation Option B: GUI toggle**
```cpp
// In SpectralProcessor.h:
bool m_useSoftLimiter = false;  // Default OFF (user preference)

// In SpectralProcessor.cu popSamples():
if (m_useSoftLimiter && std::abs(l) > softClipThreshold) {
    // ... existing tanh code ...
}
// If disabled, samples pass through unchanged

// In VisualDisplay.cpp Audio Tab:
ImGui::Checkbox("Soft Limiter (output)", &m_guiState.useSoftLimiter);
if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("When disabled, raw audio passes through.\n"
                      "Handle clipping visually in TouchDesigner instead.");
}
```

**Recommendation:** Remove entirely (Option A) per user preference - visual handling in TD is more flexible.

**Estimated time:** 30 minutes (Option A) or 1 hour (Option B with GUI)

---

## 4. Testing Infrastructure (Priority 4)

### 4.1 CLI Test Command Integration

**Problem:** TestRunner exists but isn't accessible via CLI.

**Files to modify:**
- [src/ConfigManager.cpp](src/ConfigManager.cpp)
- [src/main.cpp](src/main.cpp)

**Implementation:**
```cpp
// In ConfigManager.cpp parseCommandLine:
else if (arg == "--test" || arg == "-T") {
    settings.runTestSuite = true;
}
else if (arg == "--test-output" && i + 1 < argc) {
    settings.testOutputPath = argv[++i];
}

// In main.cpp:
#include "testing/TestRunner.h"

int main(int argc, char* argv[]) {
    // ... existing parsing ...
    
    if (settings.runTestSuite) {
        std::cout << "Running test suite...\n";
        avrt::TestRunner runner(settings.sampleRate);
        runner.setOutputPath(settings.testOutputPath.empty() ? "./test_output" : settings.testOutputPath);
        runner.setSaveWavFiles(true);
        runner.setVerbose(true);
        runner.addStandardTestSuite();
        
        auto results = runner.runAllTests();
        runner.printResults(results);
        
        return results.allPassed ? 0 : 1;
    }
    
    // ... existing app code ...
}
```

**Update help text:**
```cpp
std::cout << "  -T, --test              Run automated test suite\n";
std::cout << "  --test-output <path>    Test output directory (default: ./test_output)\n";
```

**Estimated time:** 2-3 hours

---

### 4.2 Benchmark Command

**Files to modify:**
- [src/ConfigManager.cpp](src/ConfigManager.cpp)
- [src/main.cpp](src/main.cpp)

**Implementation:**
```cpp
// Add to ProcessingSettings in Types.h:
bool runBenchmark = false;
int benchmarkIterations = 100;

// In ConfigManager.cpp:
else if (arg == "--benchmark" || arg == "-B") {
    settings.runBenchmark = true;
}
else if (arg == "--iterations" && i + 1 < argc) {
    settings.benchmarkIterations = std::stoi(argv[++i]);
}

// In main.cpp:
if (settings.runBenchmark) {
    std::cout << "Running benchmark (" << settings.benchmarkIterations << " iterations)...\n";
    
    avrt::SpectralProcessor proc;
    proc.initialize(settings.fftSize, settings.hopSize, settings.sampleRate, 
                    static_cast<avrt::WindowFunction>(settings.windowFunction));
    
    std::vector<float> testLeft(settings.fftSize, 0.0f);
    std::vector<float> testRight(settings.fftSize, 0.0f);
    
    // Generate test signal
    for (int i = 0; i < settings.fftSize; ++i) {
        testLeft[i] = std::sin(2.0f * M_PI * 1000.0f * i / settings.sampleRate);
        testRight[i] = testLeft[i];
    }
    
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int iter = 0; iter < settings.benchmarkIterations; ++iter) {
        proc.pushSamples(testLeft.data(), testRight.data(), settings.hopSize);
        while (proc.isFrameReady()) {
            auto frame = proc.getFrame();
        }
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    double totalMs = std::chrono::duration<double, std::milli>(end - start).count();
    double avgMs = totalMs / settings.benchmarkIterations;
    double fps = 1000.0 / avgMs;
    
    std::cout << "\nBenchmark Results:\n";
    std::cout << "  FFT Size: " << settings.fftSize << "\n";
    std::cout << "  Hop Size: " << settings.hopSize << "\n";
    std::cout << "  Iterations: " << settings.benchmarkIterations << "\n";
    std::cout << "  Total time: " << totalMs << " ms\n";
    std::cout << "  Average: " << avgMs << " ms/frame\n";
    std::cout << "  Max FPS: " << fps << "\n";
    
    if (settings.jsonOutput) {
        std::cout << "\n{\"benchmark\":{";
        std::cout << "\"fft_size\":" << settings.fftSize << ",";
        std::cout << "\"hop_size\":" << settings.hopSize << ",";
        std::cout << "\"iterations\":" << settings.benchmarkIterations << ",";
        std::cout << "\"total_ms\":" << totalMs << ",";
        std::cout << "\"avg_ms\":" << avgMs << ",";
        std::cout << "\"max_fps\":" << fps;
        std::cout << "}}\n";
    }
    
    return 0;
}
```

**Estimated time:** 2 hours

---

### 4.3 Parameter Sweep Test

**Files to create:**
- [src/testing/ParameterSweep.h](src/testing/ParameterSweep.h)
- [src/testing/ParameterSweep.cpp](src/testing/ParameterSweep.cpp)

**Implementation:**
```cpp
// ParameterSweep.h
#pragma once
#include "../Types.h"
#include "TestRunner.h"
#include <vector>
#include <string>

namespace avrt {

struct SweepConfig {
    std::vector<int> fftSizes = {1024, 2048, 4096, 8192};
    std::vector<int> hopSizes = {256, 512, 1024, 2048};
    std::vector<int> imageSizes = {256, 512};
};

struct SweepResult {
    int fftSize;
    int hopSize;
    int imageSize;
    TestResult testResult;
    double benchmarkMs;
};

class ParameterSweep {
public:
    ParameterSweep(int sampleRate = 48000);
    
    void setSweepConfig(const SweepConfig& config) { m_config = config; }
    void setOutputPath(const std::string& path) { m_outputPath = path; }
    
    std::vector<SweepResult> runSweep();
    void exportCSV(const std::vector<SweepResult>& results, const std::string& filename);
    void printSummary(const std::vector<SweepResult>& results);
    
private:
    SweepConfig m_config;
    std::string m_outputPath = "./sweep_output";
    int m_sampleRate;
};

} // namespace avrt
```

**Estimated time:** 4-6 hours

---

### 4.4 Unit Tests (Google Test Integration)

**Files to create:**
- [CMakeLists.txt](CMakeLists.txt) - Add test target
- [src/testing/unit/HSVEncoderTest.cpp](src/testing/unit/HSVEncoderTest.cpp)
- [src/testing/unit/RingBufferTest.cpp](src/testing/unit/RingBufferTest.cpp)
- [src/testing/unit/SpectralProcessorTest.cpp](src/testing/unit/SpectralProcessorTest.cpp)

**CMakeLists.txt addition:**
```cmake
# Fetch Google Test
include(FetchContent)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG release-1.12.1
)
FetchContent_MakeAvailable(googletest)

# Test executable
add_executable(AudioVisualizerRT_Tests
    src/testing/unit/HSVEncoderTest.cpp
    src/testing/unit/RingBufferTest.cpp
    src/testing/unit/SpectralProcessorTest.cpp
    src/HSVEncoder.cpp
    src/SpectralProcessor.cu
)
target_link_libraries(AudioVisualizerRT_Tests gtest_main ${CUDA_LIBRARIES} ${CUFFT_LIBRARIES})
enable_testing()
add_test(NAME UnitTests COMMAND AudioVisualizerRT_Tests)
```

**Example test:**
```cpp
// HSVEncoderTest.cpp
#include <gtest/gtest.h>
#include "../../HSVEncoder.h"

using namespace avrt;

TEST(HSVEncoder, AmpToSaturationRoundtrip) {
    EncodingParams params;
    
    // Test various amplitudes
    std::vector<float> testAmps = {0.001f, 0.01f, 0.1f, 0.5f, 1.0f};
    
    for (float amp : testAmps) {
        float sat = HSVEncoder::ampToSaturation(amp, params);
        float recovered = HSVEncoder::saturationToAmp(sat, params);
        EXPECT_NEAR(amp, recovered, amp * 0.01f) << "Failed for amplitude " << amp;
    }
}

TEST(HSVEncoder, PhaseToValueRoundtrip) {
    std::vector<float> testPhases = {-M_PI, -M_PI/2, 0.0f, M_PI/2, M_PI - 0.001f};
    
    for (float phase : testPhases) {
        float val = HSVEncoder::phaseToValue(phase);
        float recovered = HSVEncoder::valueToPhase(val);
        EXPECT_NEAR(phase, recovered, 0.001f) << "Failed for phase " << phase;
    }
}

TEST(HSVEncoder, FreqToHueRoundtrip) {
    EncodingParams params;
    params.minFreq = 20.0f;
    params.maxFreq = 20000.0f;
    params.useLogFrequency = true;
    
    std::vector<float> testFreqs = {20.0f, 100.0f, 1000.0f, 10000.0f, 20000.0f};
    
    for (float freq : testFreqs) {
        float hue = HSVEncoder::freqToHue(freq, params);
        float recovered = HSVEncoder::hueToFreq(hue, params);
        EXPECT_NEAR(freq, recovered, freq * 0.01f) << "Failed for freq " << freq;
    }
}
```

**Estimated time:** 8-12 hours (including all unit tests)

---

## 5. Documentation Updates (Priority 5)

### 5.1 Update Outdated Analysis Documents

**Files to update:**
- [SECTIONS_11_12_13_ANALYSIS.md](SECTIONS_11_12_13_ANALYSIS.md)
- [TECHNICAL_REVIEW_COMPLETE.md](TECHNICAL_REVIEW_COMPLETE.md)

**Changes needed:**
1. Mark Attack/Release Smoothing as ✅ Implemented
2. Mark Input/Output Gain as ✅ Implemented
3. Mark Bypass Processing as ✅ Implemented
4. Update summary tables
5. Document soft limiter implementation

**Estimated time:** 1 hour

---

### 5.2 Generate Updated Professional Manual

**Files to update:**
- [PROFESSIONAL_MANUAL.md](PROFESSIONAL_MANUAL.md)
- [scripts/PROFESSIONAL_MANUAL.html](scripts/PROFESSIONAL_MANUAL.html)

**Run:**
```powershell
cd scripts
python generate_html_report.py
```

**Estimated time:** 30 minutes

---

## Timeline Summary

| Phase | Task | Time Est. | Priority |
|-------|------|-----------|----------|
| **1.1** | SpectralProcessor race condition | 1-2 hours | CRITICAL |
| **1.2** | CUDA error checking | 1 hour | HIGH |
| **2.1** | Spout sender name runtime change | 2 hours | MEDIUM |
| **2.2** | Spout receiver name runtime change | (included in 2.1) | MEDIUM |
| **2.3** | DPI-aware GUI scaling | 4-6 hours | LOW |
| **3.1** | Three-tier amplitude handling | 3-4 hours | MEDIUM |
| **3.2** | Simple maxDb extension | 5 minutes | MEDIUM (alternative) |
| **3.3** | Remove soft limiter | 30 min | HIGH |
| **4.1** | CLI test command | 2-3 hours | MEDIUM |
| **4.2** | Benchmark command | 2 hours | MEDIUM |
| **4.3** | Parameter sweep | 4-6 hours | LOW |
| **4.4** | Unit tests (Google Test) | 8-12 hours | LOW |
| **5.1** | Update analysis docs | 1 hour | LOW |
| **5.2** | Update manual | 30 min | LOW |
| **6.1** | Phase Vocoder | 6-8 hours | Phase 2 |
| **6.2** | Multi-Resolution FFT | 20-40 hours | Phase 2 |

### Complete Remaining Work Checklist (10 Items)

| # | Item | Status | Section |
|---|------|--------|-------|
| 1 | SpectralProcessor race condition | Pending | 1.1 |
| 2 | CUDA error checking | Pending | 1.2 |
| 3 | Spout sender name runtime change | Pending | 2.1 |
| 4 | Spout receiver name runtime change | Pending | 2.1 |
| 5 | maxDb headroom extension (+6dB) | Pending | 3.2 |
| 6 | Remove soft limiter (output stage) | Pending | 3.3 |
| 7 | Testing infrastructure | Pending | 4.x |
| 8 | Documentation updates | Pending | 5.x |
| 9 | Phase Vocoder (phase coherence) | Pending (Phase 2) | 6.1 |
| 10 | Multi-Resolution FFT | Pending (Phase 2) | 6.2 |

### Recommended Implementation Order

**Sprint 1 (Critical - 4 hours):**
1. SpectralProcessor race condition (1.1)
2. CUDA error checking (1.2)
3. Remove soft limiter (3.3) - **user priority**

**Sprint 2 (Core Features - 6 hours):**
4. Spout sender/receiver name runtime change (2.1)
5. Simple maxDb extension to +6dB (3.2)
6. CLI test command (4.1)

**Sprint 3 (Polish - 10+ hours):**
7. Benchmark command (4.2)
8. DPI-aware GUI (2.3)
9. Update documentation (5.x)

**Sprint 4 (Testing - 12+ hours):**
10. Parameter sweep (4.3)
11. Unit tests (4.4)

**Phase 2 (Future - 30-50 hours):**
12. Phase Vocoder for phase coherence (6.1)
13. Multi-Resolution FFT (6.2)

---

## Quick Decision Points

### Audio Headroom: Which approach?

**Option A: Three-tier (complex)**
- Preserves full dynamic range
- Compressed headroom region
- More code complexity
- Requires careful decode matching

**Option B: Simple maxDb=6 (simple)**
- Extends linear range to +6dB
- Single line change
- Some precision loss at loud end
- Easy to understand

**Recommendation:** Start with Option B for immediate fix, consider Option A for v2.0

### CLI Test Integration: How comprehensive?

**Minimal:**
- `--test` runs standard suite
- Console output only

**Full:**
- `--test`, `--benchmark`, `--sweep`
- JSON output
- HTML report generation
- CI integration

**Recommendation:** Implement minimal first, expand later

---

*This plan supersedes outdated information in SECTIONS_11_12_13_ANALYSIS.md*
