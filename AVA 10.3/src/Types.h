#pragma once

#include <cstdint>
#include <vector>
#include <complex>
#include <string>

namespace avrt {

enum class AudioBackend {
    ASIO = 0,
    WASAPI = 1
};

// Output limiter modes for controlling how output clipping is handled
enum class LimiterMode {
    None = 0,            // No limiting - raw output (may clip)
    SoftClip = 1,        // tanh soft clipping (default)
    TapeSaturation = 2,  // Gradual tape-style saturation (lower threshold)
    AnalogWarmth = 3,    // Even-harmonic warmth distortion
    Lookahead = 4        // Lookahead limiter with smooth attack/release
};

// Test signal types for internal signal generation
enum class TestSignalType {
    Silence,          // Digital silence - for noise floor measurement
    SineSweep,        // 20Hz-20kHz logarithmic sweep
    Impulse,          // Single sample impulse
    PinkNoise,        // Pink noise (1/f spectrum)
    WhiteNoise,       // White noise
    SineWave440,      // Single frequency sine at 440Hz
    SquareWave440,    // Square wave at 440Hz
    MultiTone,        // Multiple simultaneous tones
    Transient,        // Click track for transient testing
    StereoTest,       // Hard-panned test signal
    // Complex waveforms
    SawtoothWave,     // Sawtooth (all harmonics)
    TriangleWave,     // Triangle wave (odd harmonics, 1/n^2)
    AMModulated,      // Amplitude-modulated carrier
    FMModulated,      // Frequency-modulated carrier
    HarmonicSeries,   // Fundamental + N harmonics with controllable rolloff
    MajorChord,       // Major triad (root + M3 + P5)
    FormantVowel,     // Speech-like formant synthesis (vowel sounds)
    DrumPattern,      // Synthetic kick/snare pattern
    BassLine,         // Sub-bass to bass region melodic pattern
    PadTexture,       // Slow-evolving multi-frequency pad
    // External visual source tests
    ConstantToneVisual,   // Hand-crafted visual → single tone
    MovingFreqVisual,     // Visual with time-varying hue (frequency sweep)
    PulsingAmpVisual,     // Visual with time-varying saturation (amplitude)
    StillImageDecode,     // Decode a complex still image (many frequencies)
    MovingImageDecode,    // Decode a sequence of changing images
    GradientImageDecode,  // Decode a smooth gradient image
    StripedImageDecode,   // Decode horizontal stripes (discrete freq bands)
    RandomImageDecode     // Decode noise-like random image
};

// Audio sample type (32-bit float)
using Sample = float;

// Complex type for FFT
using Complex = std::complex<float>;

// Spectral bin data
struct SpectralBin {
    float magnitude;    // Amplitude (linear)
    float phase;        // Phase in radians [-π, π]
    float frequency;    // Frequency in Hz
    float rawReal = 0.0f; // Raw real component from FFT
    float rawImag = 0.0f; // Raw imag component from FFT
};

// Single spectral frame (one FFT window)
struct SpectralFrame {
    std::vector<SpectralBin> leftBins;
    std::vector<SpectralBin> rightBins;
    int fftSize;
    int sampleRate;
    double timestamp;   // Time in seconds from start
};

// Visual frame (image data for TD)
struct VisualFrame {
    std::vector<float> pixels;  // RGBA float32 interleaved
    int width;
    int height;
    double timestamp;
    
    void resize(int w, int h) {
        width = w;
        height = h;
        pixels.resize(static_cast<size_t>(w) * h * 4, 0.0f);
    }
    
    size_t byteSize() const {
        return pixels.size() * sizeof(float);
    }
};

// Audio device info
struct AudioDeviceInfo {
    int id;
    std::string name;
    int maxInputChannels;
    int maxOutputChannels;
    int defaultSampleRate;
    bool isDefault;
};

// Processing settings
// 
// ╔════════════════════════════════════════════════════════════════════════════╗
// ║                         FFT SIZE CONFIGURATION                             ║
// ╠════════════════════════════════════════════════════════════════════════════╣
// ║ Valid FFT sizes: 1024, 2048, 4096, 8192, 16384 (must be power of 2)        ║
// ║                                                                            ║
// ║ TRADE-OFFS:                                                                ║
// ║   Smaller FFT (1024-2048): Better TIME resolution, worse frequency        ║
// ║     - Good for: Transients, percussion, rhythmic analysis                 ║
// ║     - Latency: ~21-43ms at 48kHz                                           ║
// ║     - Freq res: 46.9-23.4 Hz/bin                                           ║
// ║                                                                            ║
// ║   Larger FFT (8192-16384): Better FREQUENCY resolution, higher latency    ║
// ║     - Good for: Tonal analysis, pitch detection, harmonic content         ║
// ║     - Latency: ~170-341ms at 48kHz                                         ║
// ║     - Freq res: 5.9-2.9 Hz/bin                                             ║
// ║                                                                            ║
// ║   DEFAULT (4096): Balanced for general audio visualization                 ║
// ║     - Latency: ~85ms at 48kHz                                              ║
// ║     - Freq res: 11.7 Hz/bin                                                ║
// ║     - Frame rate: 46.875 fps with hop=1024                                 ║
// ╠════════════════════════════════════════════════════════════════════════════╣
// ║ HOP SIZE:                                                                  ║
// ║   - Default: fftSize/4 (75% overlap) for best quality reconstruction      ║
// ║   - Larger hop = higher frame rate but more artifacts                      ║
// ║   - Smaller hop = smoother but more computation                            ║
// ╚════════════════════════════════════════════════════════════════════════════╝
// 
// OPTIMAL DEFAULTS for lossless audio-visual-audio at 48kHz:
// FFT=4096 gives 2049 bins with 11.7Hz frequency resolution
// Hop=1024 gives 46.875 fps visual frame rate (close to 60fps in TD)
// Image=512x512 fits 2049 bins with binsPerRow=8 (needs 257 rows)
// Window=Hann (0) is ideal for spectral analysis
struct ProcessingSettings {
    // FFT size: Must be power of 2. Valid: 1024, 2048, 4096, 8192, 16384
    // Larger = better frequency resolution, higher latency
    // Smaller = better time resolution, lower latency
    int fftSize = 4096;          // 2049 frequency bins (recommended default)
    
    // Hop size: Samples between consecutive FFT frames
    // Typical values: fftSize/4 (75% overlap) or fftSize/2 (50% overlap)
    // Smaller = smoother output, more CPU/GPU load
    int hopSize = 1024;          // 46.875 fps at 48kHz (fftSize/4)
    int imageWidth = 512;        // Must be divisible by binsPerRow (512/8=64 ✓)
    int imageHeight = 512;       // Must be >= ceil(2049/8) = 257 rows
    int sampleRate = 48000;      // Audio sample rate (48 kHz)

    // Audio backend: ASIO preferred for lowest latency, WASAPI as fallback
    AudioBackend audioBackend = AudioBackend::WASAPI;

    // Low-latency mode: fixed small analysis window/hop for fast update rate
    // fftSize=512, hopSize=128 => 375 fps @ 48kHz, hop latency ~2.67ms
    bool lowLatencyMode = false;
    
    // Window function: 0=Hann, 1=Hamming, 2=Blackman, 3=Kaiser
    // Kaiser (beta=8) recommended: -80dB sidelobes with additive synthesis
    int windowFunction = 3;
    
    // Transport: 0=SharedMemory, 1=Spout, 2=Both
    int transportMode = 2;
    
    // Display toggles
    bool showSendDisplay = true;
    bool showReceiveDisplay = true;
    
    // Initial encoding parameter (can be changed in GUI)
    int initialBinsPerRow = 8;   // Bins per image row (1,2,4,8,16,32,64,128)
    
    // Bypass test modes for diagnosing audio issues:
    // - bypassSpout: Spout sender → Spout receiver (bypasses TouchDesigner)
    // - bypassAll: Visualizer → Sonifier direct (bypasses TD and Spout)
    // When bypassAll is true, audio goes: FFT → encode → decode → IFFT (no transport)
    bool bypassSpout = false;   // Spout self-loopback test
    bool bypassAll = false;     // Internal encode/decode test (no Spout)
    bool codecTest = false;
    bool signalPassthrough = false;
    bool loopbackTest = false;
    // Advanced Processing Options
    // Multi-resolution FFT: Different FFT sizes for different frequency bands
    // - Low frequencies: larger FFT (8192) for better resolution
    // - High frequencies: smaller FFT (1024) for better time response
    bool useMultiResolution = true;   // Use multi-resolution FFT
    
    // Phase vocoder: Phase unwrapping for artifact-free synthesis
    // - Analyzes instantaneous frequencies from phase derivatives
    // - Synthesizes smooth phases for reconstruction
    // NOTE: For lossless round-trip, keep this ON and favor horizontal continuity.
    bool usePhaseVocoder = true;      // ON for lossless reconstruction
    float hybridBlendFactor = 0.3f;   // 0=horizontal only, 1=vertical only

    // TD receive pacing/interpolation controls
    float tdFpsTarget = 120.0f;
    bool interpolateSpectralFrames = true;
    
    // Testing infrastructure options
    float testDuration = 0.0f;      // Duration in seconds (0 = run indefinitely)
    std::string logFile;            // CSV log file path (empty = no logging)
    std::string recordFile;         // WAV recording file path (empty = no recording)
    bool jsonOutput = false;        // Output metrics as JSON at end
    bool headless = false;          // Run without GUI (for automated testing)
    bool runTestSuite = false;      // Run automated test suite (-T, --test)
    bool runBenchmark = false;      // Run performance benchmark (-B, --benchmark)
    bool runStressTest = false;     // Run real-time stress test (-S, --stress) 
    bool runLiveTest = false;       // Run live audio test with actual app (-L, --live)
    int stressTestDuration = 30;    // Stress test duration in seconds
    int liveTestDuration = 10;      // Live test duration per setting in seconds
    int benchmarkIterations = 100;  // Number of iterations for benchmark
    std::string testOutputPath = "./test_output";  // Output directory for test results
    
    // Audio file playback (replaces live audio input with a WAV file)
    std::string audioFilePath;            // Path to WAV file (empty = disabled)
    bool useAudioFile = false;            // Load and analyse a WAV file instead of live input
    bool audioFileLoop = false;           // Loop the file (default: play once)

    // Test signal injection (replaces audio input with generated test signal)
    bool useTestSignal = false;           // Use internal test signal instead of audio input
    TestSignalType testSignalType = TestSignalType::SineSweep;  // Type of test signal
    float testSignalAmplitude = 0.5f;     // Test signal amplitude
    
    // Spectral data logging (detailed per-frame data)
    std::string spectralLogFile;          // Spectral data log file (empty = no logging)
    bool logSpectralData = false;         // Enable detailed spectral logging
    
    // Sample-level audio logging (raw input/output waveforms)
    std::string sampleLogFile;            // Sample-level log file (empty = no logging)
    bool logSampleData = false;           // Enable sample-level audio logging
    bool logAllBins = false;              // Log all bins instead of sampling (for spectral log)
    
    // Live test recording options
    std::string recordInputFile;          // Record input audio separately (for comparison)
    float testFrequency = 440.0f;         // Frequency for sine test signals
    
    // Number of unique frequency bins from real-valued FFT
    // IMPORTANT: The +1 is NOT optional - it represents the Nyquist bin!
    // Real FFT of size N produces N/2+1 unique bins:
    //   - Bin 0: DC component (0 Hz)
    //   - Bins 1 to N/2-1: Positive frequencies
    //   - Bin N/2: Nyquist frequency (sampleRate/2)
    // Examples: FFT 1024 → 513 bins, FFT 4096 → 2049 bins
    // Discarding the +1 would lose the highest frequency and break reconstruction.
    int getEffectiveFftSize() const { return lowLatencyMode ? 512 : fftSize; }
    int getEffectiveHopSize() const { return lowLatencyMode ? 128 : hopSize; }
    int getNumBins() const { return getEffectiveFftSize() / 2 + 1; }
    float getFrameRate() const { return static_cast<float>(sampleRate) / getEffectiveHopSize(); }
    
    // Calculate minimum image height needed
    int getRequiredImageHeight(int binsPerRow = 8) const {
        return (getNumBins() + binsPerRow - 1) / binsPerRow;
    }
    
    // Validate FFT size (must be power of 2 and in supported range)
    static bool isValidFFTSize(int size) {
        // Check power of 2
        if (size <= 0 || (size & (size - 1)) != 0) return false;
        // Check supported range: 512-16384
        return size >= 512 && size <= 16384;
    }
    
    // Get latency in milliseconds for given FFT/hop/sample rate
    float getLatencyMs() const {
        return (static_cast<float>(getEffectiveFftSize()) / sampleRate) * 1000.0f;
    }
    
    // Get frequency resolution in Hz per bin
    float getFrequencyResolution() const {
        return static_cast<float>(sampleRate) / getEffectiveFftSize();
    }
};

// Transport status
struct TransportStatus {
    bool sharedMemConnected = false;
    bool spoutSendConnected = false;
    bool spoutReceiveConnected = false;
    uint64_t framesSent = 0;
    uint64_t framesReceived = 0;
    double lastSendTime = 0;
    double lastReceiveTime = 0;
};

// Audio Quality Metrics - for comparing input vs output
struct AudioQualityMetrics {
    float inputRms = 0.0f;          // RMS level of input audio
    float outputRms = 0.0f;         // RMS level of reconstructed output
    float rmsError = 0.0f;          // RMS of difference between input and output
    float snrDb = 0.0f;             // Signal-to-noise ratio in dB
    float correlation = 0.0f;       // Cross-correlation coefficient (-1 to 1)
    float spectralError = 0.0f;     // Average spectral magnitude error
    uint64_t samplesCompared = 0;   // Number of samples compared
    float peakError = 0.0f;         // Maximum absolute difference
    float detectedLatencyMs = 0.0f; // Auto-detected latency in milliseconds
    int detectedLatencySamples = 0; // Auto-detected latency in samples
};

// Performance metrics
struct PerformanceMetrics {
    double audioLatencyMs = 0;
    double fftTimeMs = 0;
    double encodeTimeMs = 0;
    double transportTimeMs = 0;
    double totalLatencyMs = 0;
    float cpuUsage = 0;
    float gpuUsage = 0;
    int droppedFrames = 0;
};

// ============================================================================
// COMPREHENSIVE DIAGNOSTIC METRICS
// For real-time monitoring and debugging of the audio-visual pipeline
// ============================================================================

// Audio signal diagnostics (input and output)
struct AudioSignalMetrics {
    float peakL = 0.0f;           // Peak amplitude left channel (0-1+)
    float peakR = 0.0f;           // Peak amplitude right channel (0-1+)
    float peakDb = -120.0f;       // Peak in dB (max of L/R)
    float rmsL = 0.0f;            // RMS level left
    float rmsR = 0.0f;            // RMS level right
    float rmsDb = -120.0f;        // RMS in dB
    bool clipped = false;         // Whether clipping occurred
    float clipAmount = 0.0f;      // Amount over 1.0 if clipped
    int clipCount = 0;            // Number of clipped samples this frame
    float dominantFreq = 0.0f;    // Frequency of highest magnitude bin (Hz)
    float dominantHue = 0.0f;     // Hue mapping of dominant frequency (0-1)
    float dominantMagnitude = 0.0f; // Magnitude of dominant frequency
    int dominantBin = 0;          // Bin index of dominant frequency
};

// FFT/Spectral diagnostics
struct SpectralDiagnostics {
    int fftSize = 0;              // Current FFT size
    int hopSize = 0;              // Current hop size
    int numBins = 0;              // Number of frequency bins
    int nonZeroBins = 0;          // Bins above noise threshold
    float maxMagnitude = 0.0f;    // Maximum bin magnitude
    float avgMagnitude = 0.0f;    // Average magnitude across bins
    float spectralCentroid = 0.0f; // Brightness metric (Hz)
    float normFactor = 0.0f;      // FFT normalization factor used
    float windowCoherentGain = 0.0f; // Window function coherent gain
    
    // Diagnostic logging checkpoints (for debugging saturation issues)
    float inputPeakBeforeFFT = 0.0f;      // Peak after windowing, before FFT
    float rawMagnitudeMax = 0.0f;          // Max magnitude before normalization
    float normalizedMagnitudeMax = 0.0f;   // Max magnitude after normalization
};

// Encoding/Decoding diagnostics
struct EncodingDiagnostics {
    float maxSaturation = 0.0f;   // Highest saturation in encoded frame
    float minSaturation = 0.0f;   // Lowest non-zero saturation
    float avgSaturation = 0.0f;   // Average saturation
    float dominantHue = 0.0f;     // Hue of loudest bin
    float dominantSaturation = 0.0f; // Saturation of loudest bin
    float dominantValue = 0.0f;   // Value (phase) of loudest bin
    int pixelsWritten = 0;        // Non-black pixels in frame
    float encodeTimeMs = 0.0f;    // Encoding time
    float decodeTimeMs = 0.0f;    // Decoding time
};

// Spout/Transport diagnostics
struct TransportDiagnostics {
    bool senderActive = false;
    bool receiverActive = false;
    float sendFps = 0.0f;
    float receiveFps = 0.0f;
    int sendDropped = 0;
    int receiveDropped = 0;
    
    // HSV analysis of sent/received frames
    float sentDominantHue = 0.0f;
    float sentDominantSaturation = 0.0f;
    float receivedDominantHue = 0.0f;
    float receivedDominantSaturation = 0.0f;
};

// Buffer/Timing diagnostics
struct BufferDiagnostics {
    int inputRingLevel = 0;       // Current samples in input ring buffer
    int inputRingMin = 0;         // Minimum observed
    int inputRingMax = 0;         // Maximum observed
    int outputRingLevel = 0;      // Current samples in output ring buffer
    int outputRingMin = 0;
    int outputRingMax = 0;
    int underrunCount = 0;        // Total buffer underruns
    int overrunCount = 0;         // Total buffer overruns
    float latencyMs = 0.0f;       // Estimated end-to-end latency
};

// Phase continuity diagnostics
struct PhaseDiagnostics {
    int phaseJumps = 0;           // Discontinuities > π/2 between frames
    float maxPhaseJump = 0.0f;    // Largest phase discontinuity (radians)
    float avgPhaseDelta = 0.0f;   // Mean phase change between frames
    float phaseCoherence = 0.0f;  // Phase consistency score (0-1)
};

// Frame integrity diagnostics
struct FrameDiagnostics {
    uint64_t framesProcessed = 0; // Total frames processed
    uint64_t framesSent = 0;      // Frames sent via transport
    uint64_t framesReceived = 0;  // Frames received via transport
    int framesSkipped = 0;        // Processing skips detected
    int framesDuplicated = 0;     // Repeated frames detected
    float frameDropRate = 0.0f;   // Drop percentage
};

// System/Environment diagnostics
struct SystemDiagnostics {
    size_t gpuMemoryUsed = 0;     // CUDA memory used
    size_t gpuMemoryTotal = 0;    // Total GPU memory
    size_t processRamUsed = 0;    // Process memory usage
    size_t systemRamTotal = 0;    // Total system memory
    float cpuLoad = 0.0f;         // CPU utilization
    std::string gpuName;          // GPU device name
    std::string cudaVersion;      // CUDA version
};

// Master diagnostic container
struct DiagnosticMetrics {
    AudioSignalMetrics audioInput;
    AudioSignalMetrics audioOutput;
    SpectralDiagnostics spectral;
    EncodingDiagnostics encoding;
    TransportDiagnostics transport;
    BufferDiagnostics buffers;
    PhaseDiagnostics phase;
    FrameDiagnostics frames;
    SystemDiagnostics system;
    
    // Error tracking
    std::string lastError;
    int errorCount = 0;
    int cudaErrors = 0;
    int wasapiErrors = 0;
    
    // Timestamp
    double timestamp = 0.0;
};

} // namespace avrt
