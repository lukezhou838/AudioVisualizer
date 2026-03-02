# Section 4: Automated Testing & Measurement Infrastructure

## 4.1 Existing Test Rig

### Current Testing Infrastructure

**AudioVisualizerRT-Review** currently has **no dedicated test suite**. However, several testing-related features exist:

#### Built-in Measurement Capabilities

| Feature | Location | Description |
|---------|----------|-------------|
| **Quality Metrics** | [Application.cpp](src/Application.cpp#L850-L980) | Real-time SNR, correlation, latency measurement using cross-correlation |
| **Audio Diagnostics** | [Application.cpp](src/Application.cpp#L560-L630) | Ring buffer monitoring, underrun/overrun tracking |
| **WASAPI Diagnostics** | [AudioEngine.cpp](src/AudioEngine.cpp#L656-L706) | Hardware-level output monitoring (dropped frames, buffer state) |
| **Parameter Validation** | [Application.cpp](src/Application.cpp#L70-L180) | Pre-flight parameter compatibility check |
| **Loopback Mode** | [ConfigManager.cpp](src/ConfigManager.cpp#L85-L90) | `--loopback` flag for self-testing via Spout |
| **Internal Loopback** | [Application.cpp](src/Application.cpp#L520-L550) | Encode→decode without Spout (codec quality testing) |

#### Quality Metrics Currently Tracked (Types.h)

```cpp
struct AudioQualityMetrics {
    float inputRms;              // RMS level of input audio
    float outputRms;             // RMS level of reconstructed output
    float rmsError;              // RMS of difference between input and output
    float snrDb;                 // Signal-to-noise ratio in dB
    float correlation;           // Cross-correlation coefficient (-1 to 1)
    float spectralError;         // Average spectral magnitude error
    float peakError;             // Maximum absolute difference
    float detectedLatencyMs;     // Auto-detected latency in milliseconds
    int detectedLatencySamples;  // Auto-detected latency in samples
};
```

#### SpectralWorkbench Test Infrastructure (Separate Project)

The [SpectralWorkbench](../SpectralWorkbench/src/testing/) project contains a more complete test framework:

| Component | File | Purpose |
|-----------|------|---------|
| **TestRunner** | [TestRunner.h](../SpectralWorkbench/src/testing/TestRunner.h) | Orchestrates test execution |
| **QualityMetrics** | [QualityMetrics.h](../SpectralWorkbench/src/testing/QualityMetrics.h) | Audio comparison algorithms |
| **TestSignalGenerator** | [TestSignalGenerator.h](../SpectralWorkbench/src/testing/TestSignalGenerator.h) | Synthetic test signal creation |
| **WavWriter** | [WavWriter.h](../SpectralWorkbench/src/testing/WavWriter.h) | Test output file recording |

**Available Tests in SpectralWorkbench:**
- `testLoopback()` - Audio→Spectral→Audio roundtrip
- `testLatency()` - Processing latency measurement
- `testFrequencyAccuracy()` - Frequency domain accuracy
- `testTransientPreservation()` - Transient handling
- `testStereoImaging()` - Stereo separation
- `testDynamicRange()` - Dynamic range preservation
- `testHSVRoundtrip()` - HSV encode/decode accuracy

### Can It Run All Parameter Combinations?

**No.** Current limitations:

1. **No Automated Parameter Sweep** - Manual configuration required for each test
2. **No Batch Execution** - Single configuration per run
3. **No Automated Report Generation** - Console output only
4. **No Regression Database** - No historical comparison

### Can It Collect Performance Data Independently?

**Partially.** Current capabilities:

| Capability | Status | Notes |
|------------|--------|-------|
| FFT timing | ✅ Yes | `m_spectralProcessor->getLastFFTTimeMs()` |
| CPU usage | ⚠️ Basic | `AudioEngine::getCpuLoad()` |
| GPU memory | ✅ Yes | CUDA `cudaMemGetInfo()` |
| Buffer health | ✅ Yes | Ring buffer min/max/current |
| WASAPI state | ✅ Yes | Dropped frames, buffer padding |
| Quality metrics | ✅ Yes | SNR, correlation, latency |
| **External log file** | ❌ No | All output to console only |
| **CSV/JSON export** | ❌ No | No structured data export |

---

## 4.2 Required Data Collection Infrastructure

### Comprehensive Data Collection Requirements

#### 4.2.1 Measured Values

| Metric | Description | Collection Point | Priority |
|--------|-------------|------------------|----------|
| **SNR (dB)** | Input vs. output signal-to-noise ratio | After decode | Critical |
| **THD** | Total Harmonic Distortion | Spectral analysis | High |
| **Latency (ms)** | End-to-end processing delay | Cross-correlation | Critical |
| **Frequency Response** | Deviation from flat response | Sweep test | High |
| **Phase Error** | Phase deviation across frequencies | Per-bin comparison | Medium |
| **Stereo Separation** | L/R channel crosstalk | Mono signals | Medium |
| **Dynamic Range** | Quiet-to-loud preservation | Multi-level test | High |
| **Transient Response** | Attack/decay preservation | Click/impulse test | High |

#### 4.2.2 Errors and Exceptions

| Error Type | Description | Collection Method |
|------------|-------------|-------------------|
| **WASAPI Errors** | GetBuffer failures, device errors | Error code tracking |
| **CUDA Errors** | GPU kernel failures, memory errors | cudaGetLastError() |
| **Buffer Overflows** | Ring buffer full condition | Counter tracking |
| **Buffer Underruns** | Ring buffer empty condition | Counter tracking |
| **NaN/Inf Samples** | Corrupt audio data | Sample validation |
| **Clipping Events** | Samples exceeding [-1, 1] | Sample clamping |
| **Spout Failures** | Transport disconnections | Connection state |
| **Exceptions** | C++ exceptions in processing | try/catch wrapper |

#### 4.2.3 States and State Transitions

```
States to Track:
├── AudioEngine State
│   ├── UNINITIALIZED → INITIALIZED → RUNNING → STOPPED
│   └── Error substates (DEVICE_ERROR, FORMAT_ERROR)
├── SpectralProcessor State
│   ├── UNINITIALIZED → READY → PROCESSING
│   └── Frame states (WAITING, FRAME_READY, FRAME_SENT)
├── Transport State (Spout/SharedMem)
│   ├── DISCONNECTED → CONNECTING → CONNECTED
│   └── SEND_ACTIVE, RECEIVE_ACTIVE
└── Application State
    ├── STARTUP → RUNNING → SHUTDOWN
    └── Substates (DEVICE_CHANGE, PARAM_CHANGE)
```

#### 4.2.4 Frequency and Amplitude Content Over Time

| Data Type | Format | Sample Rate | Storage |
|-----------|--------|-------------|---------|
| **Spectral Magnitude** | float[numBins] | Per FFT frame | Binary or CSV |
| **Spectral Phase** | float[numBins] | Per FFT frame | Binary |
| **Time-domain Audio** | float[] stereo | Sample rate | WAV file |
| **Visual Frames** | RGBA float[] | Frame rate | PNG sequence or video |
| **Spectrograms** | 2D magnitude | Per test | PNG export |

#### 4.2.5 Headphone Output Stage Measurements

| Measurement | Method | Equipment |
|-------------|--------|-----------|
| **Pre-DAC Level** | WASAPI peak tracking | Software only |
| **Buffer State** | WASAPI padding/available | Software only |
| **True Output Level** | External loopback | Audio interface |
| **Accuracy vs. Input** | Loopback comparison | Audio interface |
| **Real Latency** | Click measurement | Microphone or loopback |

---

## 4.3 Analysis Tools

### Current Analysis Capabilities

| Tool | Status | Description |
|------|--------|-------------|
| **Real-time Quality Display** | ✅ Exists | SNR, correlation, latency in status bar |
| **Audio Diagnostics Console** | ✅ Exists | Periodic buffer health reports |
| **Parameter Validation** | ✅ Exists | Pre-run compatibility check |
| **Spectral Debug Output** | ✅ Exists | Periodic bin statistics |
| **Visual Debug Output** | ✅ Exists | Periodic pixel statistics |
| **Offline Analysis Tool** | ❌ Missing | Post-hoc data analysis |
| **Comparison Tool** | ❌ Missing | Before/after regression |
| **Report Generator** | ❌ Missing | PDF/HTML test reports |

### Required Analysis Tools

#### 4.3.1 Offline Analysis Pipeline

```
┌─────────────┐     ┌──────────────┐     ┌─────────────┐
│  Test Run   │────▶│  Data Files  │────▶│  Analyzer   │
│  (CLI)      │     │  (.csv/.wav) │     │  (Python)   │
└─────────────┘     └──────────────┘     └─────────────┘
                                                │
                    ┌───────────────────────────┘
                    ▼
         ┌─────────────────────┐
         │  Analysis Outputs   │
         ├─────────────────────┤
         │ • Frequency plots   │
         │ • Latency graphs    │
         │ • Quality metrics   │
         │ • Regression report │
         │ • HTML dashboard    │
         └─────────────────────┘
```

#### 4.3.2 Recommended Tool Stack

| Tool | Purpose | Format |
|------|---------|--------|
| **Python Script** | Data processing and plotting | matplotlib, numpy, scipy |
| **SQLite Database** | Test result storage | Structured query support |
| **HTML Report Gen** | Human-readable reports | Jinja2 templates |
| **WAV Comparator** | Audio file analysis | scipy.io.wavfile |
| **Spectrogram Gen** | Visual frequency analysis | librosa |

#### 4.3.3 Analysis Functions Needed

```python
# Proposed analysis_tools.py structure
class AudioAnalyzer:
    def calculate_snr(signal, noise) -> float
    def calculate_thd(signal, fundamental_freq, sample_rate) -> float
    def detect_latency(input, output, max_lag) -> int
    def frequency_response(sweep_in, sweep_out) -> np.array
    def phase_response(input, output, fft_size) -> np.array
    def find_distortion_peaks(spectrum) -> List[float]

class TestReporter:
    def generate_html_report(results: TestResults) -> str
    def generate_comparison(baseline, current) -> ComparisonReport
    def plot_frequency_response(data) -> matplotlib.Figure
    def create_dashboard(all_results) -> str
```

---

## 4.4 CLI Recommendations

### What is a CLI?

A **Command Line Interface (CLI)** is a text-based interface for running programs without a graphical user interface. CLIs are essential for:

- **Automation** - Scripts can invoke commands programmatically
- **CI/CD Integration** - Build systems can run tests automatically
- **Batch Processing** - Run multiple configurations in sequence
- **Remote Execution** - Run tests via SSH on headless machines
- **Reproducibility** - Exact commands can be documented and repeated

### Proposed AudioVisualizerRT CLI Design

#### Core Design Principles

1. **Subcommand Architecture** - `avrt <command> [options]`
2. **JSON Output Mode** - Machine-readable output for automation
3. **Exit Codes** - Standard return codes for scripting
4. **Config File Support** - Load settings from YAML/JSON files
5. **Quiet/Verbose Modes** - Control output verbosity

#### Command Structure

```
AudioVisualizerRT CLI

Usage: avrt <command> [options]

Commands:
  run          Start real-time processing (current behavior)
  test         Run automated tests
  benchmark    Run performance benchmarks
  analyze      Analyze audio/data files
  config       Manage configuration
  devices      List/manage audio devices

Global Options:
  -c, --config <file>    Load configuration from file
  -o, --output <dir>     Output directory for results
  -q, --quiet            Minimal output
  -v, --verbose          Detailed output
  --json                 JSON output format
  -h, --help             Show help
  --version              Show version
```

#### Detailed Command Specifications

##### `avrt run` - Real-time Processing

```
avrt run [options]

Options:
  -i, --input <id>         Input device ID (-1 for default)
  -o, --output <id>        Output device ID (-1 for default)
  -f, --fft <size>         FFT size (1024, 2048, 4096, 8192)
  -p, --hop <size>         Hop size (256, 512, 1024, 2048)
  -s, --size <px>          Image size (64, 128, 256, 512)
  -r, --samplerate <hz>    Sample rate (44100, 48000, 96000)
  -w, --window <type>      Window (hann, hamming, blackman, kaiser)
  -t, --transport <mode>   Transport (spout, sharedmem, both)
  --loopback               Loopback test mode
  --internal-loopback      Internal codec test mode
  --no-display             Headless mode
  --duration <seconds>     Run for specified duration then exit
  --record <file.wav>      Record input/output to WAV files
  --log <file.csv>         Log metrics to CSV file

Examples:
  avrt run --loopback --duration 60 --log metrics.csv
  avrt run -f 4096 -p 512 --record output.wav
```

##### `avrt test` - Automated Testing

```
avrt test [options] [test-names...]

Test Selection:
  --all                Run all tests (default)
  --loopback           Loopback roundtrip test
  --latency            Latency measurement
  --frequency          Frequency accuracy test
  --transient          Transient preservation test
  --stereo             Stereo imaging test
  --dynamic            Dynamic range test
  --hsv                HSV encode/decode test
  --sweep              Parameter sweep test

Options:
  --preset <n>         Quality preset (0=Quality, 1=Balanced, 2=LowLatency)
  --duration <sec>     Test signal duration
  --threshold <json>   Custom pass/fail thresholds
  --iterations <n>     Number of test repetitions
  --save-wav           Save test audio files
  --save-spectral      Save spectral data
  --baseline <file>    Compare against baseline results
  --report <file>      Generate HTML report

Parameter Sweep:
  --sweep-fft          Sweep FFT sizes
  --sweep-hop          Sweep hop sizes
  --sweep-window       Sweep window functions
  --sweep-all          Full parameter matrix

Examples:
  avrt test --all --report report.html
  avrt test --frequency --sweep-fft --json > results.json
  avrt test --loopback --iterations 10 --baseline baseline.json
```

##### `avrt benchmark` - Performance Benchmarks

```
avrt benchmark [options]

Benchmarks:
  --fft                FFT/iFFT performance
  --encode             HSV encoding performance
  --decode             HSV decoding performance
  --transport          Spout/SharedMem throughput
  --full-pipeline      End-to-end pipeline
  --memory             Memory usage analysis
  --gpu                GPU utilization

Options:
  --iterations <n>     Benchmark iterations (default: 1000)
  --warmup <n>         Warmup iterations (default: 100)
  --sizes <list>       FFT sizes to test (comma-separated)

Examples:
  avrt benchmark --fft --sizes 1024,2048,4096,8192
  avrt benchmark --full-pipeline --json
```

##### `avrt analyze` - Offline Analysis

```
avrt analyze <input-files> [options]

Input Types:
  *.wav                Audio files
  *.csv                Metrics logs
  *.json               Test results

Analysis Types:
  --snr                Calculate SNR
  --thd                Calculate THD
  --latency            Detect latency
  --frequency          Frequency response
  --compare <ref>      Compare against reference file
  --spectrogram        Generate spectrogram image

Options:
  --fft-size <n>       FFT size for analysis
  --output <dir>       Output directory
  --format <type>      Output format (png, svg, json)

Examples:
  avrt analyze input.wav output.wav --compare --snr
  avrt analyze test_*.csv --frequency --spectrogram
```

##### `avrt config` - Configuration Management

```
avrt config <subcommand>

Subcommands:
  show                 Show current configuration
  create <file>        Create default config file
  validate <file>      Validate configuration file
  set <key> <value>    Set configuration value
  get <key>            Get configuration value

Examples:
  avrt config create avrt.yaml
  avrt config set fftSize 4096
  avrt config validate avrt.yaml
```

##### `avrt devices` - Device Management

```
avrt devices [options]

Options:
  --input              List input devices
  --output             List output devices
  --spout              List Spout senders
  --format <type>      Output format (table, json)
  --test <id>          Test device with tone

Examples:
  avrt devices --json
  avrt devices --test 0 --duration 2
```

#### Exit Codes

| Code | Meaning |
|------|---------|
| 0 | Success |
| 1 | General error |
| 2 | Invalid arguments |
| 3 | Configuration error |
| 4 | Device error |
| 5 | Test failure |
| 6 | Benchmark failure |
| 10+ | Specific test failures |

#### JSON Output Schema

```json
{
  "version": "1.0",
  "timestamp": "2026-02-08T12:00:00Z",
  "command": "test",
  "configuration": {
    "fftSize": 4096,
    "hopSize": 1024,
    "imageSize": 512,
    "sampleRate": 48000
  },
  "results": {
    "tests": [
      {
        "name": "loopback",
        "passed": true,
        "metrics": {
          "snrDb": 45.2,
          "correlation": 0.998,
          "latencyMs": 23.1
        },
        "duration": 3.5
      }
    ],
    "summary": {
      "total": 7,
      "passed": 6,
      "failed": 1,
      "duration": 45.2
    }
  }
}
```

---

## 4.5 Test Suite Design

### Unit Tests

#### SpectralProcessor Tests

```cpp
namespace tests {
// FFT accuracy tests
TEST(SpectralProcessor, FFT_SingleTone_CorrectBin);
TEST(SpectralProcessor, FFT_MultiTone_AllBinsPresent);
TEST(SpectralProcessor, FFT_PhasePreservation);
TEST(SpectralProcessor, IFFT_PerfectReconstruction);
TEST(SpectralProcessor, Window_EnergyNormalization);
TEST(SpectralProcessor, Window_SymmetryCheck);
TEST(SpectralProcessor, OverlapAdd_NoDiscontinuities);
TEST(SpectralProcessor, OverlapAdd_EnergyPreservation);

// Edge cases
TEST(SpectralProcessor, Handle_ZeroInput);
TEST(SpectralProcessor, Handle_DCOnly);
TEST(SpectralProcessor, Handle_NyquistFreq);
TEST(SpectralProcessor, Handle_MaxAmplitude);
}
```

#### HSVEncoder Tests

```cpp
namespace tests {
// Encoding accuracy
TEST(HSVEncoder, Encode_FrequencyToHue_LogMapping);
TEST(HSVEncoder, Encode_AmplitudeToSaturation_DbScale);
TEST(HSVEncoder, Encode_PhaseToValue_Wrapped);
TEST(HSVEncoder, Encode_StereoSeparation);
TEST(HSVEncoder, Encode_BinPacking_NoClobber);

// Decoding accuracy
TEST(HSVEncoder, Decode_HueToFrequency_Inverse);
TEST(HSVEncoder, Decode_SaturationToAmplitude_Inverse);
TEST(HSVEncoder, Decode_ValueToPhase_Inverse);

// Roundtrip
TEST(HSVEncoder, Roundtrip_SingleBin_Lossless);
TEST(HSVEncoder, Roundtrip_AllBins_MinimalLoss);
TEST(HSVEncoder, Roundtrip_EdgeFrequencies);
TEST(HSVEncoder, Roundtrip_QuietSignal_NoNaN);
}
```

#### AudioEngine Tests

```cpp
namespace tests {
// Device enumeration
TEST(AudioEngine, ListInputDevices_NonEmpty);
TEST(AudioEngine, ListOutputDevices_NonEmpty);
TEST(AudioEngine, GetDefaultDevice_Valid);

// Initialization
TEST(AudioEngine, Init_DefaultDevices_Success);
TEST(AudioEngine, Init_InvalidDevice_GracefulFail);
TEST(AudioEngine, Init_SampleRateMismatch_Negotiate);

// Callback
TEST(AudioEngine, Callback_ReceivesCorrectFrameSize);
TEST(AudioEngine, Callback_BuffersCorrectlyInterleaved);
TEST(AudioEngine, Callback_HandlesUnderrun);
}
```

#### Transport Tests

```cpp
namespace tests {
// SharedMemory
TEST(SharedMemoryTransport, Init_CreateSharedMem);
TEST(SharedMemoryTransport, Send_FrameAvailable);
TEST(SharedMemoryTransport, Receive_MatchesSent);
TEST(SharedMemoryTransport, Disconnect_Reconnect);

// Spout
TEST(SpoutTransport, Init_SenderRegisters);
TEST(SpoutTransport, Send_FrameVisible);
TEST(SpoutTransport, Receive_MatchesSent);
TEST(SpoutTransport, Handle_ReceiverNotReady);
}
```

### Integration Tests

```cpp
namespace integration {

// Full Pipeline Tests
TEST(Pipeline, AudioIn_FFT_Encode_Decode_IFFT_AudioOut);
TEST(Pipeline, InternalLoopback_Quality_MeeThreshold);
TEST(Pipeline, SpoutLoopback_Quality_MeeThreshold);
TEST(Pipeline, ParameterChange_NoAudioGlitch);
TEST(Pipeline, DeviceChange_NoAudioGlitch);

// Signal-specific Tests  
TEST(Pipeline, SineWave_1kHz_HighSNR);
TEST(Pipeline, SineSweep_AllFrequencies_Accurate);
TEST(Pipeline, ImpulseResponse_TransientPreserved);
TEST(Pipeline, WhiteNoise_SpectrumFlat);
TEST(Pipeline, Stereo_ChannelSeparation_High);
TEST(Pipeline, Silence_NoNoise);
TEST(Pipeline, MaxAmplitude_NoClipping);

// Stress Tests
TEST(Pipeline, LongDuration_NoMemoryLeak);
TEST(Pipeline, HighCPU_NoUnderruns);
TEST(Pipeline, RapidParamChange_Stable);
}
```

### Performance Benchmarks

```cpp
namespace benchmarks {

// FFT Performance
BENCHMARK(FFT_1024);
BENCHMARK(FFT_2048);
BENCHMARK(FFT_4096);
BENCHMARK(FFT_8192);
BENCHMARK(IFFT_1024);
BENCHMARK(IFFT_2048);
BENCHMARK(IFFT_4096);
BENCHMARK(IFFT_8192);

// Encoding Performance
BENCHMARK(HSVEncode_256x256);
BENCHMARK(HSVEncode_512x512);
BENCHMARK(HSVEncode_1024x1024);
BENCHMARK(HSVDecode_256x256);
BENCHMARK(HSVDecode_512x512);
BENCHMARK(HSVDecode_1024x1024);

// Transport Performance
BENCHMARK(SpoutSend_256);
BENCHMARK(SpoutSend_512);
BENCHMARK(SpoutReceive_256);
BENCHMARK(SpoutReceive_512);
BENCHMARK(SharedMemSend_512);
BENCHMARK(SharedMemReceive_512);

// Full Pipeline
BENCHMARK(FullPipeline_4096_1024_512);
BENCHMARK(FullPipeline_2048_512_256);
BENCHMARK(FullPipeline_1024_256_128);
}
```

### Regression Tests

#### Baseline Metrics (To Be Established)

| Test | Metric | Baseline Target | Tolerance |
|------|--------|-----------------|-----------|
| Loopback SNR | SNR (dB) | > 40 dB | ± 2 dB |
| Loopback Correlation | Correlation | > 0.95 | ± 0.02 |
| Latency | Latency (ms) | < 50 ms | ± 5 ms |
| Frequency Accuracy | Max Error | < 0.5 bin | ± 0.1 bin |
| Phase Accuracy | Max Error | < 0.1 rad | ± 0.05 rad |
| FFT Time | Time (ms) | < 1.0 ms | ± 0.2 ms |
| Encode Time | Time (ms) | < 0.5 ms | ± 0.1 ms |

#### Regression Test Script

```yaml
# regression_tests.yaml
name: AudioVisualizerRT Regression Suite
baseline_file: baseline_results.json

tests:
  - name: quality_regression
    command: avrt test --all --json
    metrics_to_compare:
      - snrDb
      - correlation
      - latencyMs
    tolerance:
      snrDb: 2.0
      correlation: 0.02
      latencyMs: 5.0

  - name: performance_regression
    command: avrt benchmark --full-pipeline --json
    metrics_to_compare:
      - fftTimeMs
      - encodeTimeMs
      - decodeTimeMs
    tolerance:
      fftTimeMs: 0.2
      encodeTimeMs: 0.1
      decodeTimeMs: 0.1

  - name: parameter_sweep
    command: avrt test --sweep-all --json
    expected_pass_rate: 0.95
```

### Test Execution Framework

#### Directory Structure

```
AudioVisualizerRT-Review/
├── tests/
│   ├── unit/
│   │   ├── test_spectral_processor.cpp
│   │   ├── test_hsv_encoder.cpp
│   │   ├── test_audio_engine.cpp
│   │   └── test_transport.cpp
│   ├── integration/
│   │   ├── test_pipeline.cpp
│   │   └── test_signals.cpp
│   ├── benchmarks/
│   │   └── benchmark_all.cpp
│   ├── fixtures/
│   │   ├── test_sine_1khz.wav
│   │   ├── test_sweep.wav
│   │   └── test_impulse.wav
│   ├── baselines/
│   │   └── baseline_v1.0.json
│   └── CMakeLists.txt
├── tools/
│   ├── analyze.py
│   ├── generate_report.py
│   └── run_regression.py
└── scripts/
    ├── run_all_tests.ps1
    └── ci_test.ps1
```

#### CMake Test Configuration

```cmake
# tests/CMakeLists.txt
find_package(GTest REQUIRED)
find_package(benchmark REQUIRED)

# Unit tests
add_executable(unit_tests
    unit/test_spectral_processor.cpp
    unit/test_hsv_encoder.cpp
    unit/test_audio_engine.cpp
    unit/test_transport.cpp
)
target_link_libraries(unit_tests GTest::gtest_main AudioVisualizerRT_lib)

# Integration tests
add_executable(integration_tests
    integration/test_pipeline.cpp
    integration/test_signals.cpp
)
target_link_libraries(integration_tests GTest::gtest_main AudioVisualizerRT_lib)

# Benchmarks
add_executable(benchmarks
    benchmarks/benchmark_all.cpp
)
target_link_libraries(benchmarks benchmark::benchmark AudioVisualizerRT_lib)

# Register tests
include(GoogleTest)
gtest_discover_tests(unit_tests)
gtest_discover_tests(integration_tests)
```

---

## Summary

### Current State

| Area | Status | Coverage |
|------|--------|----------|
| Unit Tests | ❌ None | 0% |
| Integration Tests | ⚠️ Manual | ~20% |
| Benchmarks | ⚠️ Ad-hoc | ~10% |
| CLI Interface | ⚠️ Basic | ~30% |
| Data Collection | ⚠️ Console only | ~40% |
| Analysis Tools | ❌ None | 0% |
| Regression Suite | ❌ None | 0% |

### Priority Implementation Roadmap

1. **Phase 1: CLI Enhancement** (1-2 weeks)
   - Add `--duration` for timed runs
   - Add `--log` for CSV export
   - Add `--record` for WAV output
   - Add `--json` output mode

2. **Phase 2: Test Framework** (2-3 weeks)
   - Port TestRunner from SpectralWorkbench
   - Implement unit tests for core components
   - Create test signal fixtures

3. **Phase 3: Analysis Tools** (1-2 weeks)
   - Python analysis scripts
   - HTML report generator
   - Baseline comparison tool

4. **Phase 4: CI Integration** (1 week)
   - GitHub Actions workflow
   - Automated regression testing
   - Performance tracking
