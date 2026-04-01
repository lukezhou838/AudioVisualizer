#pragma once

#include "../Types.h"
#include <string>
#include <vector>

namespace avrt {

// TestSignalType is defined in ../Types.h

// Quality preset types
enum class QualityPreset {
    Quality,      // Best quality, higher latency (FFT=8192, Hop=2048)
    Balanced,     // Good balance (FFT=4096, Hop=1024) - default
    LowLatency    // Lowest latency, acceptable quality (FFT=2048, Hop=256)
};

// Extended audio quality metrics with test context
struct TestAudioQualityMetrics : public AudioQualityMetrics {
    std::string testName;
    std::string testResult;
    float peakInput = 0.0f;
    float peakOutput = 0.0f;
    
    // Stability metrics (for detecting warbling/pumping)
    float amplitudeVarianceDb = 0.0f;     // RMS variance over time windows (dB)
    float amplitudeMaxDeviationDb = 0.0f; // Maximum deviation from mean (dB)
    float frequencyVarianceHz = 0.0f;     // Spectral centroid variance (Hz)
};

// Individual test result
struct TestResult {
    std::string testName;
    bool passed = false;
    TestAudioQualityMetrics metrics;
    std::string details;
    double durationMs = 0.0;
};

// Test suite results
struct TestSuiteResults {
    std::vector<TestResult> results;
    int totalTests = 0;
    int passedTests = 0;
    int failedTests = 0;
    double totalDurationMs = 0.0;
    
    bool allPassed() const { return failedTests == 0 && totalTests > 0; }
};

// Quality thresholds for pass/fail
// Note: These are defaults for audio-visual-audio pipeline testing
// Individual tests can set more specific thresholds
struct QualityThresholds {
    float minSNRDb = 20.0f;           // Minimum acceptable SNR (realistic for HSV codec)
    float maxRMSError = 0.5f;         // Maximum RMS error (50% - lossy pipeline)
    float minCorrelation = 0.9f;      // Minimum correlation (shape preservation)
    float maxPhaseError = 0.5f;       // Maximum phase error (radians)
    float maxLatencyMs = 500.0f;      // Maximum acceptable latency (windowing overhead)
};

// Spectral configuration from preset
struct SpectralConfig {
    int fftSize = 4096;
    int hopSize = 1024;
    int sampleRate = 48000;
    int windowType = 1;  // 0=Rect, 1=Hann, 2=Hamming, 3=Blackman
};

// Get configuration for a quality preset
inline SpectralConfig getPresetConfig(QualityPreset preset) {
    SpectralConfig config;
    config.sampleRate = 48000;
    
    switch (preset) {
        case QualityPreset::Quality:
            config.fftSize = 8192;
            config.hopSize = 2048;
            break;
        case QualityPreset::Balanced:
            config.fftSize = 4096;
            config.hopSize = 1024;
            break;
        case QualityPreset::LowLatency:
            config.fftSize = 2048;
            config.hopSize = 256;
            break;
    }
    
    return config;
}

} // namespace avrt
