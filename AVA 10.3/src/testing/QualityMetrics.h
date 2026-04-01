#pragma once

#include "Types.h"
#include <vector>
#include <string>

namespace avrt {

/**
 * Audio quality measurement and comparison utilities.
 * Provides SNR, correlation, latency detection and other quality metrics.
 */
class QualityMetrics {
public:
    QualityMetrics(int sampleRate = 48000);
    
    // Compare two audio buffers and compute metrics
    TestAudioQualityMetrics compare(const std::vector<float>& original,
                                    const std::vector<float>& processed,
                                    int latencyCompensation = 0);
    
    // Individual metric calculations
    float calculateRMS(const std::vector<float>& buffer) const;
    float calculatePeak(const std::vector<float>& buffer) const;
    float calculateSNR(const std::vector<float>& signal, 
                       const std::vector<float>& noise) const;
    float calculateCorrelation(const std::vector<float>& a, 
                               const std::vector<float>& b) const;
    
    // Detect latency between two signals using cross-correlation
    int detectLatency(const std::vector<float>& original,
                      const std::vector<float>& processed,
                      int maxLatencySamples = 48000) const;
    
    // Stability measurement (for detecting warbling/pumping/drift)
    // Returns variance in dB over windowed segments
    float calculateAmplitudeStability(const std::vector<float>& buffer,
                                      int windowSizeSamples = 4800) const;
    
    // Returns max deviation from mean RMS in dB
    float calculateAmplitudeMaxDeviation(const std::vector<float>& buffer,
                                         int windowSizeSamples = 4800) const;
    
    // Returns frequency variance via spectral centroid analysis (Hz)
    float calculateFrequencyStability(const std::vector<float>& buffer,
                                      int windowSizeSamples = 4800) const;
    
    // Spectral comparison
    float calculateSpectralError(const SpectralFrame& original,
                                 const SpectralFrame& processed) const;
    float calculatePhaseError(const SpectralFrame& original,
                              const SpectralFrame& processed) const;
    
    // Generate report string
    std::string generateReport(const TestAudioQualityMetrics& metrics) const;
    
    // Evaluate quality against thresholds
    bool evaluateQuality(const TestAudioQualityMetrics& metrics, 
                         const QualityThresholds& thresholds = QualityThresholds()) const;

private:
    int m_sampleRate;
};

} // namespace avrt
