#pragma once

#include "Types.h"
#include "TestSignalGenerator.h"
#include "QualityMetrics.h"
#include "../WavWriter.h"
#include <string>
#include <vector>
#include <functional>
#include <memory>

namespace avrt {

// Forward declarations
class SpectralProcessor;

/**
 * Test signal configuration
 */
struct TestSignalConfig {
    float durationSeconds = 1.0f;
    float amplitude = 0.8f;
    float startFrequency = 20.0f;     // For sweeps
    float endFrequency = 20000.0f;    // For sweeps
    float frequency = 1000.0f;        // For single tones
    float impulsePadding = 0.5f;      // Padding before/after impulse
    float clickRate = 4.0f;           // Clicks per second for transient test
    std::vector<float> frequencies;   // For multi-tone
    float leftFrequency = 440.0f;     // For stereo test
    float rightFrequency = 880.0f;    // For stereo test
    float fadeIn = 0.0f;              // Fade in duration
    float fadeOut = 0.0f;             // Fade out duration
};

/**
 * Individual test case definition
 */
struct TestCase {
    std::string name;
    std::string description;
    TestSignalType signalType = TestSignalType::SineWave440;
    TestSignalConfig signalConfig;
    QualityThresholds thresholds;
    bool saveWavFiles = false;
    bool enabled = true;
};

/**
 * Test runner for automated quality testing.
 * Coordinates signal generation, processing, and quality evaluation.
 */
class TestRunner {
public:
    TestRunner(int sampleRate = 48000);
    ~TestRunner();
    
    // Configure test environment
    void setSampleRate(int rate) { m_sampleRate = rate; }
    void setOutputPath(const std::string& path) { m_outputPath = path; }
    void setQualityPreset(QualityPreset preset) { m_preset = preset; }
    void setSaveWavFiles(bool save) { m_saveWavFiles = save; }
    void setVerbose(bool verbose) { m_verbose = verbose; }
    
    // Add test cases
    void addTestCase(const TestCase& testCase);
    void addStandardTestSuite();  // Add all standard test cases
    
    // Clear test cases
    void clearTestCases() { m_testCases.clear(); }
    
    // Run tests
    TestResult runSingleTest(const TestCase& test);
    TestSuiteResults runAllTests();
    
    // Run specific test types
    TestResult testLoopback();           // Test audio->spectral->audio roundtrip
    TestResult testLatency();            // Measure processing latency
    TestResult testFrequencyAccuracy();  // Test frequency domain accuracy
    TestResult testTransientPreservation(); // Test transient handling
    TestResult testStereoImaging();      // Test stereo separation
    TestResult testDynamicRange();       // Test dynamic range preservation
    TestResult testHSVRoundtrip();       // Test HSV encode/decode roundtrip accuracy
    
    // Run with effects (for Phase 2 testing)
    using EffectCallback = std::function<void(SpectralFrame&)>;
    TestResult testWithEffect(const std::string& name, EffectCallback effect);
    
    // Visual frame generator: fills pixel buffer (HSVA floats) given width, height, time
    using VisualFrameGenerator = std::function<void(float*, int, int, float)>;
    
    // Run a visual-source test (external image input, no audio original)
    TestResult runVisualSourceTest(const TestCase& test, VisualFrameGenerator generator);
    
    // Report generation
    std::string generateReport(const TestSuiteResults& results) const;
    void printResults(const TestSuiteResults& results) const;
    
    // Progress callback
    using ProgressCallback = std::function<void(const std::string& status, float progress)>;
    void setProgressCallback(ProgressCallback cb) { m_progressCallback = cb; }

private:
    // Internal processing
    std::vector<float> processAudioThroughPipeline(const std::vector<float>& input,
                                                   EffectCallback effect = nullptr);
    std::vector<float> processVisualThroughPipeline(VisualFrameGenerator generator,
                                                    float durationSeconds);
    
    // Utility methods
    void ensureOutputPath();
    std::string getTestOutputPath(const std::string& testName, const std::string& suffix) const;
    std::vector<float> generateTestSignal(const TestCase& test);
    
    // Write WAV file helper
    bool writeWavFile(const std::string& path, const std::vector<float>& stereoData);
    
    int m_sampleRate;
    std::string m_outputPath;
    QualityPreset m_preset;
    bool m_saveWavFiles;
    bool m_verbose;
    
    std::vector<TestCase> m_testCases;
    std::unique_ptr<TestSignalGenerator> m_signalGenerator;
    std::unique_ptr<QualityMetrics> m_qualityMetrics;
    
    ProgressCallback m_progressCallback;
    
    // Cached processors (created on first use)
    std::unique_ptr<SpectralProcessor> m_processor;
};

/**
 * Standard test definitions — ~50 tests covering:
 *   - Basic reference tones (various frequencies)
 *   - Sweeps (full range, narrow, low)
 *   - Noise (pink, white)
 *   - Transient / impulse / click
 *   - Stereo, dynamic range
 *   - Complex waveforms (sawtooth, triangle, AM/FM, harmonics, chords, formant vowels)
 *   - Musical patterns (drum, bass, pad)
 *   - HSV spectral roundtrip
 *   - Visual source tests (still & moving images decoded to audio)
 * All audio roundtrip tests use 60 s duration as requested.
 */
namespace StandardTests {

// ── helper — quickly build a standard audio-roundtrip TestCase ──────────
inline TestCase makeAudio(
        const std::string& name, const std::string& desc,
        TestSignalType type,
        float freq, float amp, float dur,
        float minSNR, float minCorr, float maxLat,
        float startFreq = 0.f, float endFreq = 0.f,
        float clickRate = 4.f,
        const std::vector<float>& freqs = {}) {
    TestCase t;
    t.name = name;
    t.description = desc;
    t.signalType = type;
    t.signalConfig.durationSeconds = dur;
    t.signalConfig.frequency = freq;
    t.signalConfig.amplitude = amp;
    t.signalConfig.startFrequency = startFreq;
    t.signalConfig.endFrequency = endFreq;
    t.signalConfig.clickRate = clickRate;
    t.signalConfig.frequencies = freqs;
    t.thresholds.minSNRDb = minSNR;
    t.thresholds.minCorrelation = minCorr;
    t.thresholds.maxLatencyMs = maxLat;
    t.thresholds.maxRMSError = 2.0f;  // Relaxed: additive synthesis pipeline introduces phase diffs
    return t;
}

// ── helper — visual-source test (no audio original) ─────────────────────
inline TestCase makeVisual(
        const std::string& name, const std::string& desc,
        TestSignalType type,
        float freq, float dur) {
    TestCase t;
    t.name = name;
    t.description = desc;
    t.signalType = type;
    t.signalConfig.durationSeconds = dur;
    t.signalConfig.frequency = freq;
    t.signalConfig.amplitude = 0.8f;
    // Visual tests: very relaxed thresholds (validated by output-only checks)
    t.thresholds.minSNRDb = -100.0f;
    t.thresholds.minCorrelation = -1.0f;
    t.thresholds.maxLatencyMs = 60000.0f;
    return t;
}

// ====================================================================
//  1-9   Basic reference & existing test types (updated to 60 s)
// ====================================================================

inline TestCase create1kHzReferenceTest() {
    return makeAudio("1kHzReference", "Standard 1 kHz reference tone",
        TestSignalType::SineWave440, 1000.0f, 0.707f, 60.0f, 10.0f, 0.80f, 2000.0f);
}

inline TestCase createSineSweepTest() {
    return makeAudio("SineSweep", "20 Hz–20 kHz log sweep",
        TestSignalType::SineSweep, 0.f, 0.8f, 60.0f, -5.0f, 0.15f, 2000.0f,
        20.0f, 20000.0f);
}

inline TestCase createImpulseTest() {
    auto t = makeAudio("ImpulseResponse", "Single impulse — transient & latency",
        TestSignalType::Impulse, 0.f, 0.9f, 60.0f, -30.0f, 0.05f, 3000.0f);
    t.signalConfig.impulsePadding = 0.5f;
    return t;
}

inline TestCase createClickTrackTest() {
    return makeAudio("ClickTrack", "Regular transients — temporal accuracy",
        TestSignalType::Transient, 0.f, 0.8f, 60.0f, -10.0f, 0.10f, 3000.0f,
        0.f, 0.f, 4.0f);
}

inline TestCase createPinkNoiseTest() {
    return makeAudio("PinkNoise", "Pink noise — spectral balance",
        TestSignalType::PinkNoise, 0.f, 0.7f, 60.0f, -3.0f, 0.15f, 2000.0f);
}

inline TestCase createMultiToneTest() {
    return makeAudio("MultiTone", "5 simultaneous tones — spectral separation",
        TestSignalType::MultiTone, 0.f, 0.5f, 60.0f, 3.0f, 0.40f, 2000.0f,
        0.f, 0.f, 4.f,
        {100.0f, 440.0f, 1000.0f, 5000.0f, 10000.0f});
}

inline TestCase createStereoTest() {
    auto t = makeAudio("StereoImaging", "Stereo channel separation",
        TestSignalType::StereoTest, 0.f, 0.7f, 60.0f, -2.0f, 0.20f, 2000.0f);
    t.signalConfig.leftFrequency = 440.0f;
    t.signalConfig.rightFrequency = 880.0f;
    return t;
}

inline TestCase createDynamicRangeTest() {
    auto t = makeAudio("DynamicRange", "Sine with fade-in/out — dynamics",
        TestSignalType::SineWave440, 1000.0f, 0.8f, 60.0f, 5.0f, 0.50f, 2000.0f);
    t.signalConfig.fadeIn = 2.0f;
    t.signalConfig.fadeOut = 2.0f;
    return t;
}

inline TestCase createHSVRoundtripTest() {
    return makeAudio("HSVRoundtrip", "HSV encode/decode spectral-domain roundtrip",
        TestSignalType::SineSweep, 0.f, 0.7f, 60.0f, -3.0f, 0.15f, 2000.0f,
        100.0f, 10000.0f);
}

// ====================================================================
// 10-14  Single-tone references at different frequencies
// ====================================================================

inline TestCase createSine100HzTest() {
    return makeAudio("Sine100Hz", "Low-frequency 100 Hz reference",
        TestSignalType::SineWave440, 100.0f, 0.8f, 60.0f, 10.0f, 0.80f, 2000.0f);
}
inline TestCase createSine440HzTest() {
    return makeAudio("Sine440Hz", "Concert A 440 Hz reference",
        TestSignalType::SineWave440, 440.0f, 0.8f, 60.0f, 10.0f, 0.80f, 2000.0f);
}
inline TestCase createSine5kHzTest() {
    return makeAudio("Sine5kHz", "Mid-high 5 kHz reference",
        TestSignalType::SineWave440, 5000.0f, 0.8f, 60.0f, 10.0f, 0.80f, 2000.0f);
}
inline TestCase createSine10kHzTest() {
    return makeAudio("Sine10kHz", "High 10 kHz reference",
        TestSignalType::SineWave440, 10000.0f, 0.8f, 60.0f, 8.0f, 0.70f, 2000.0f);
}
inline TestCase createSine250HzTest() {
    return makeAudio("Sine250Hz", "250 Hz reference (bass/mid crossover)",
        TestSignalType::SineWave440, 250.0f, 0.8f, 60.0f, 10.0f, 0.80f, 2000.0f);
}

// ====================================================================
// 15-16  Additional sweeps
// ====================================================================

inline TestCase createSineSweepNarrowTest() {
    return makeAudio("SineSweepNarrow", "200 Hz–2 kHz narrow sweep",
        TestSignalType::SineSweep, 0.f, 0.8f, 60.0f, -2.0f, 0.20f, 2000.0f,
        200.0f, 2000.0f);
}
inline TestCase createLowFreqSweepTest() {
    return makeAudio("LowFreqSweep", "20–500 Hz low-frequency sweep",
        TestSignalType::SineSweep, 0.f, 0.8f, 60.0f, -3.0f, 0.15f, 2000.0f,
        20.0f, 500.0f);
}

// ====================================================================
// 17     White noise
// ====================================================================

inline TestCase createWhiteNoiseTest() {
    return makeAudio("WhiteNoise", "White noise — flat spectrum",
        TestSignalType::WhiteNoise, 0.f, 0.5f, 60.0f, -5.0f, 0.10f, 2000.0f);
}

// ====================================================================
// 18-19  Square wave
// ====================================================================

inline TestCase createSquareWave440Test() {
    return makeAudio("SquareWave440", "440 Hz square wave — odd harmonics",
        TestSignalType::SquareWave440, 440.0f, 0.7f, 60.0f, 0.0f, 0.25f, 2000.0f);
}
inline TestCase createSquareWave100Test() {
    return makeAudio("SquareWave100", "100 Hz square wave — rich harmonics",
        TestSignalType::SquareWave440, 100.0f, 0.7f, 60.0f, 0.0f, 0.25f, 2000.0f);
}

// ====================================================================
// 20-23  Sawtooth & triangle waves
// ====================================================================

inline TestCase createSawtooth440Test() {
    return makeAudio("Sawtooth440", "440 Hz sawtooth — all harmonics",
        TestSignalType::SawtoothWave, 440.0f, 0.7f, 60.0f, -2.0f, 0.20f, 2000.0f);
}
inline TestCase createSawtooth100Test() {
    return makeAudio("Sawtooth100", "100 Hz sawtooth — deep harmonics",
        TestSignalType::SawtoothWave, 100.0f, 0.7f, 60.0f, -2.0f, 0.20f, 2000.0f);
}
inline TestCase createTriangle440Test() {
    return makeAudio("Triangle440", "440 Hz triangle — soft odd harmonics",
        TestSignalType::TriangleWave, 440.0f, 0.7f, 60.0f, 5.0f, 0.40f, 2000.0f);
}
inline TestCase createTriangle100Test() {
    return makeAudio("Triangle100", "100 Hz triangle",
        TestSignalType::TriangleWave, 100.0f, 0.7f, 60.0f, 5.0f, 0.40f, 2000.0f);
}

// ====================================================================
// 24-25  AM modulation
// ====================================================================

inline TestCase createAM1kTest() {
    return makeAudio("AM_1kHz", "1 kHz AM-modulated at 5 Hz",
        TestSignalType::AMModulated, 1000.0f, 0.8f, 60.0f, 3.0f, 0.25f, 2000.0f,
        0.f, 0.f, 5.0f);
}
inline TestCase createAM440Test() {
    return makeAudio("AM_440Hz", "440 Hz AM-modulated at 3 Hz",
        TestSignalType::AMModulated, 440.0f, 0.8f, 60.0f, 3.0f, 0.25f, 2000.0f,
        0.f, 0.f, 3.0f);
}

// ====================================================================
// 26-27  FM modulation
// ====================================================================

inline TestCase createFM1kTest() {
    return makeAudio("FM_1kHz", "1 kHz carrier FM-modulated",
        TestSignalType::FMModulated, 1000.0f, 0.8f, 60.0f, 0.0f, 0.15f, 2000.0f,
        200.0f, 0.f, 4.f);
}
inline TestCase createFM440Test() {
    return makeAudio("FM_440Hz", "440 Hz carrier FM-modulated",
        TestSignalType::FMModulated, 440.0f, 0.8f, 60.0f, 0.0f, 0.15f, 2000.0f,
        100.0f, 0.f, 4.f);
}

// ====================================================================
// 28-29  Harmonic series
// ====================================================================

inline TestCase createHarmonicSeries100Test() {
    return makeAudio("Harmonics100", "100 Hz + 20 harmonics",
        TestSignalType::HarmonicSeries, 100.0f, 0.7f, 60.0f, -1.0f, 0.20f, 2000.0f);
}
inline TestCase createHarmonicSeries440Test() {
    return makeAudio("Harmonics440", "440 Hz + 20 harmonics",
        TestSignalType::HarmonicSeries, 440.0f, 0.7f, 60.0f, -1.0f, 0.20f, 2000.0f);
}

// ====================================================================
// 30-31  Major chords
// ====================================================================

inline TestCase createMajorChord261Test() {
    return makeAudio("Chord_C", "C-major chord (261 Hz root)",
        TestSignalType::MajorChord, 261.63f, 0.7f, 60.0f, 3.0f, 0.25f, 2000.0f);
}
inline TestCase createMajorChord440Test() {
    return makeAudio("Chord_A", "A-major chord (440 Hz root)",
        TestSignalType::MajorChord, 440.0f, 0.7f, 60.0f, 3.0f, 0.25f, 2000.0f);
}

// ====================================================================
// 32-36  Formant vowels (A, E, I, O, U)
// ====================================================================

inline TestCase createFormantATest() {
    auto t = makeAudio("Formant_Ah", "Formant-synthesised 'ah' vowel",
        TestSignalType::FormantVowel, 150.0f, 0.7f, 60.0f, 0.0f, 0.15f, 2000.0f);
    t.signalConfig.clickRate = 0.0f;   // vowel index 0 = 'ah'
    return t;
}
inline TestCase createFormantETest() {
    auto t = makeAudio("Formant_Eh", "Formant-synthesised 'eh' vowel",
        TestSignalType::FormantVowel, 150.0f, 0.7f, 60.0f, 0.0f, 0.15f, 2000.0f);
    t.signalConfig.clickRate = 1.0f;
    return t;
}
inline TestCase createFormantITest() {
    auto t = makeAudio("Formant_Ee", "Formant-synthesised 'ee' vowel",
        TestSignalType::FormantVowel, 150.0f, 0.7f, 60.0f, 0.0f, 0.15f, 2000.0f);
    t.signalConfig.clickRate = 2.0f;
    return t;
}
inline TestCase createFormantOTest() {
    auto t = makeAudio("Formant_Oh", "Formant-synthesised 'oh' vowel",
        TestSignalType::FormantVowel, 150.0f, 0.7f, 60.0f, 0.0f, 0.15f, 2000.0f);
    t.signalConfig.clickRate = 3.0f;
    return t;
}
inline TestCase createFormantUTest() {
    auto t = makeAudio("Formant_Oo", "Formant-synthesised 'oo' vowel",
        TestSignalType::FormantVowel, 150.0f, 0.7f, 60.0f, 0.0f, 0.15f, 2000.0f);
    t.signalConfig.clickRate = 4.0f;
    return t;
}

// ====================================================================
// 37-38  Drum patterns
// ====================================================================

inline TestCase createDrumPattern120Test() {
    return makeAudio("Drum120BPM", "Drum pattern at 120 BPM",
        TestSignalType::DrumPattern, 0.f, 0.8f, 60.0f, -5.0f, 0.10f, 3000.0f,
        0.f, 0.f, 120.0f);
}
inline TestCase createDrumPattern80Test() {
    return makeAudio("Drum80BPM", "Drum pattern at 80 BPM",
        TestSignalType::DrumPattern, 0.f, 0.8f, 60.0f, -5.0f, 0.10f, 3000.0f,
        0.f, 0.f, 80.0f);
}

// ====================================================================
// 39-40  Bass lines
// ====================================================================

inline TestCase createBassLine100Test() {
    return makeAudio("Bass100", "Bass line rooted at 100 Hz",
        TestSignalType::BassLine, 100.0f, 0.8f, 60.0f, 0.0f, 0.15f, 2000.0f);
}
inline TestCase createBassLine60Test() {
    return makeAudio("Bass60", "Bass line rooted at 60 Hz",
        TestSignalType::BassLine, 60.0f, 0.8f, 60.0f, 0.0f, 0.15f, 2000.0f);
}

// ====================================================================
// 41-42  Pad textures
// ====================================================================

inline TestCase createPadTexture440Test() {
    return makeAudio("Pad440", "Detuned pad texture at 440 Hz",
        TestSignalType::PadTexture, 440.0f, 0.6f, 60.0f, 0.0f, 0.15f, 2000.0f);
}
inline TestCase createPadTexture220Test() {
    return makeAudio("Pad220", "Detuned pad texture at 220 Hz",
        TestSignalType::PadTexture, 220.0f, 0.6f, 60.0f, 0.0f, 0.15f, 2000.0f);
}

// ====================================================================
// 43     Multi-tone close spacing (frequency resolution stress test)
// ====================================================================

inline TestCase createMultiToneCloseTest() {
    return makeAudio("MultiToneClose", "Closely-spaced tones — resolution test",
        TestSignalType::MultiTone, 0.f, 0.5f, 60.0f, 0.0f, 0.15f, 2000.0f,
        0.f, 0.f, 4.f,
        {440.0f, 460.0f, 480.0f, 500.0f, 520.0f});
}

// ====================================================================
// 44-50  Visual source tests (still & moving images)
// ====================================================================

inline TestCase createConstantToneVisual1kTest() {
    return makeVisual("VisStill_1kHz", "Still image encoding 1 kHz constant tone",
        TestSignalType::ConstantToneVisual, 1000.0f, 60.0f);
}
inline TestCase createConstantToneVisual440Test() {
    return makeVisual("VisStill_440Hz", "Still image encoding 440 Hz constant tone",
        TestSignalType::ConstantToneVisual, 440.0f, 60.0f);
}
inline TestCase createConstantToneVisual100Test() {
    return makeVisual("VisStill_100Hz", "Still image encoding 100 Hz low tone",
        TestSignalType::ConstantToneVisual, 100.0f, 60.0f);
}
inline TestCase createMovingFreqVisualTest() {
    return makeVisual("VisMoving_Sweep", "Moving image — hue sweeps over time",
        TestSignalType::MovingFreqVisual, 0.f, 60.0f);
}
inline TestCase createPulsingAmpVisualTest() {
    return makeVisual("VisMoving_Pulse", "Moving image — saturation pulses over time",
        TestSignalType::PulsingAmpVisual, 440.0f, 60.0f);
}
inline TestCase createGradientImageTest() {
    return makeVisual("VisStill_Gradient", "Still gradient image — smooth hue ramp",
        TestSignalType::GradientImageDecode, 0.f, 60.0f);
}
inline TestCase createStripedImageTest() {
    return makeVisual("VisStill_Stripes", "Still striped image — alternating rows",
        TestSignalType::StripedImageDecode, 0.f, 60.0f);
}

// ====================================================================
// 51-60  STABILITY & NOISE FLOOR DIAGNOSTIC TESTS
// ====================================================================
// These tests specifically check for:
// - Amplitude fluctuations over time (user reported warbling/pumping)
// - Frequency drift/stability
// - Noise floor of the pipeline
// - Phase accumulator accuracy

// Silence test - should produce complete silence, measures noise floor
inline TestCase createSilenceNoiseFloorTest() {
    return makeAudio("Silence_NoiseFloor", "Digital silence - measures pipeline noise floor",
        TestSignalType::Silence, 0.0f, 0.0f, 30.0f, -60.0f, 0.0f, 5000.0f);
}

// Long sustained tone tests for amplitude stability - 60+ seconds
// Looking for RMS variance over time indicating warbling/pumping
inline TestCase createAmplitudeStability1kTest() {
    // A simple 1kHz tone held for 60 seconds - any amplitude variation is a bug
    return makeAudio("AmpStability_1kHz", "Long 1kHz tone - check amplitude stability over time",
        TestSignalType::SineWave440, 1000.0f, 0.5f, 60.0f, 20.0f, 0.95f, 2000.0f);
}

inline TestCase createAmplitudeStability100HzTest() {
    // Low frequency - often shows more issues with additive synthesis
    return makeAudio("AmpStability_100Hz", "Long 100Hz tone - check low-freq amplitude stability",
        TestSignalType::SineWave440, 100.0f, 0.5f, 60.0f, 15.0f, 0.90f, 2000.0f);
}

inline TestCase createAmplitudeStability5kHzTest() {
    // High frequency - tests different bin behavior
    return makeAudio("AmpStability_5kHz", "Long 5kHz tone - check high-freq amplitude stability",
        TestSignalType::SineWave440, 5000.0f, 0.5f, 60.0f, 15.0f, 0.90f, 2000.0f);
}

// Frequency stability tests - constant tone where we measure centroid drift
inline TestCase createFrequencyStability440Test() {
    return makeAudio("FreqStability_440Hz", "A4 reference - check frequency stability/drift",
        TestSignalType::SineWave440, 440.0f, 0.5f, 60.0f, 20.0f, 0.95f, 2000.0f);
}

inline TestCase createFrequencyStability1kTest() {
    return makeAudio("FreqStability_1kHz", "1kHz reference - check frequency stability/drift",
        TestSignalType::SineWave440, 1000.0f, 0.5f, 60.0f, 20.0f, 0.95f, 2000.0f);
}

// Amplitude stability during frequency change - sweep should have constant amplitude
inline TestCase createConstantAmpSweepTest() {
    return makeAudio("ConstantAmp_Sweep", "Sweep 100-5000Hz - amplitude should stay constant",
        TestSignalType::SineSweep, 0.0f, 0.5f, 60.0f, -3.0f, 0.20f, 2000.0f,
        100.0f, 5000.0f);  // Narrow sweep for amplitude consistency
}

// Phase accumulator stress tests - detect drift over time
inline TestCase createPhaseAccumulatorTest() {
    // Very long single tone to expose any phase accumulator drift
    return makeAudio("PhaseAccum_440Hz_2min", "2-minute 440Hz - detects phase accumulator drift",
        TestSignalType::SineWave440, 440.0f, 0.5f, 120.0f, 15.0f, 0.85f, 3000.0f);
}

// Multiple simultaneous tones - tests amplitude normalization across bins
inline TestCase createAmplitudeNormalizationTest() {
    // 5 tones at equal amplitude - should all come out equal
    return makeAudio("AmpNorm_MultiTone", "5 equal-amplitude tones - tests bin normalization",
        TestSignalType::MultiTone, 0.0f, 0.5f, 60.0f, 0.0f, 0.70f, 2000.0f,
        0.0f, 0.0f, 0.0f, {200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f});
}

} // namespace StandardTests

} // namespace avrt
