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
 * Standard test definitions
 */
namespace StandardTests {

inline TestCase createSineSweepTest() {
    TestCase test;
    test.name = "SineSweep";
    test.description = "20Hz-20kHz logarithmic sweep to test frequency accuracy";
    test.signalType = TestSignalType::SineSweep;
    test.signalConfig.durationSeconds = 3.0f;
    test.signalConfig.amplitude = 0.8f;
    test.signalConfig.startFrequency = 20.0f;
    test.signalConfig.endFrequency = 20000.0f;
    test.thresholds.minSNRDb = 25.0f;
    test.thresholds.minCorrelation = 0.85f;
    test.thresholds.maxLatencyMs = 200.0f;
    return test;
}

inline TestCase createImpulseTest() {
    TestCase test;
    test.name = "ImpulseResponse";
    test.description = "Single impulse to test transient response and latency";
    test.signalType = TestSignalType::Impulse;
    test.signalConfig.durationSeconds = 1.0f;
    test.signalConfig.amplitude = 0.9f;
    test.signalConfig.impulsePadding = 0.5f;
    test.thresholds.minSNRDb = -20.0f;
    test.thresholds.minCorrelation = 0.1f;
    test.thresholds.maxLatencyMs = 300.0f;
    return test;
}

inline TestCase createClickTrackTest() {
    TestCase test;
    test.name = "ClickTrack";
    test.description = "Regular transients to test temporal accuracy";
    test.signalType = TestSignalType::Transient;
    test.signalConfig.durationSeconds = 2.0f;
    test.signalConfig.amplitude = 0.8f;
    test.signalConfig.clickRate = 4.0f;
    test.thresholds.minSNRDb = 0.0f;
    test.thresholds.minCorrelation = 0.5f;
    test.thresholds.maxLatencyMs = 700.0f;
    return test;
}

inline TestCase createPinkNoiseTest() {
    TestCase test;
    test.name = "PinkNoise";
    test.description = "Pink noise to test spectral balance preservation";
    test.signalType = TestSignalType::PinkNoise;
    test.signalConfig.durationSeconds = 2.0f;
    test.signalConfig.amplitude = 0.7f;
    test.thresholds.minSNRDb = 20.0f;
    test.thresholds.minCorrelation = 0.8f;
    test.thresholds.maxLatencyMs = 200.0f;
    return test;
}

inline TestCase createMultiToneTest() {
    TestCase test;
    test.name = "MultiTone";
    test.description = "Multiple simultaneous frequencies to test spectral separation";
    test.signalType = TestSignalType::MultiTone;
    test.signalConfig.durationSeconds = 2.0f;
    test.signalConfig.amplitude = 0.5f;
    test.signalConfig.frequencies = {100.0f, 440.0f, 1000.0f, 5000.0f, 10000.0f};
    test.thresholds.minSNRDb = 8.0f;
    test.thresholds.minCorrelation = 0.9f;
    test.thresholds.maxLatencyMs = 300.0f;
    return test;
}

inline TestCase createStereoTest() {
    TestCase test;
    test.name = "StereoImaging";
    test.description = "Stereo test signal to verify channel separation";
    test.signalType = TestSignalType::StereoTest;
    test.signalConfig.durationSeconds = 2.0f;
    test.signalConfig.amplitude = 0.7f;
    test.signalConfig.leftFrequency = 440.0f;
    test.signalConfig.rightFrequency = 880.0f;
    test.thresholds.minSNRDb = 5.0f;
    test.thresholds.minCorrelation = 0.9f;
    test.thresholds.maxLatencyMs = 200.0f;
    return test;
}

inline TestCase createDynamicRangeTest() {
    TestCase test;
    test.name = "DynamicRange";
    test.description = "Sine wave with varying amplitude to test dynamics";
    test.signalType = TestSignalType::SineWave440;
    test.signalConfig.durationSeconds = 3.0f;
    test.signalConfig.frequency = 1000.0f;
    test.signalConfig.amplitude = 0.8f;
    test.signalConfig.fadeIn = 0.5f;
    test.signalConfig.fadeOut = 0.5f;
    test.thresholds.minSNRDb = 25.0f;
    test.thresholds.minCorrelation = 0.95f;
    test.thresholds.maxLatencyMs = 200.0f;
    return test;
}

inline TestCase create1kHzReferenceTest() {
    TestCase test;
    test.name = "1kHzReference";
    test.description = "Standard 1kHz reference tone";
    test.signalType = TestSignalType::SineWave440;
    test.signalConfig.durationSeconds = 1.0f;
    test.signalConfig.frequency = 1000.0f;
    test.signalConfig.amplitude = 0.707f;  // -3dB
    test.thresholds.minSNRDb = 25.0f;
    test.thresholds.minCorrelation = 0.99f;
    test.thresholds.maxLatencyMs = 1000.0f;
    return test;
}

inline TestCase createHSVRoundtripTest() {
    TestCase test;
    test.name = "HSVRoundtrip";
    test.description = "Test HSV encode/decode roundtrip with Hue=freq, Sat=amp, Val=phase";
    test.signalType = TestSignalType::SineSweep;
    test.signalConfig.durationSeconds = 2.0f;
    test.signalConfig.amplitude = 0.7f;
    test.signalConfig.startFrequency = 100.0f;
    test.signalConfig.endFrequency = 10000.0f;
    test.thresholds.minSNRDb = 25.0f;
    test.thresholds.minCorrelation = 0.95f;
    test.thresholds.maxPhaseError = 0.05f;
    test.thresholds.maxLatencyMs = 200.0f;
    return test;
}

} // namespace StandardTests

} // namespace avrt
