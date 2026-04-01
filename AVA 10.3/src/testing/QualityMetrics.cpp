#include "QualityMetrics.h"
#define _USE_MATH_DEFINES
#include <cmath>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <numeric>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace avrt {

QualityMetrics::QualityMetrics(int sampleRate)
    : m_sampleRate(sampleRate)
{
}

TestAudioQualityMetrics QualityMetrics::compare(const std::vector<float>& original,
                                                const std::vector<float>& processed,
                                                int latencyCompensation) {
    TestAudioQualityMetrics metrics;
    
    if (original.empty() || processed.empty()) {
        metrics.testResult = "Empty input buffers";
        return metrics;
    }
    
    // Auto-detect latency if not specified
    if (latencyCompensation == 0) {
        latencyCompensation = detectLatency(original, processed);
    }
    
    metrics.detectedLatencySamples = latencyCompensation;
    metrics.detectedLatencyMs = static_cast<float>(latencyCompensation) / m_sampleRate * 1000.0f;
    
    // Align buffers
    size_t compareLength = std::min(original.size(), processed.size());
    if (latencyCompensation > 0 && static_cast<size_t>(latencyCompensation) < compareLength) {
        compareLength -= latencyCompensation;
    }
    
    std::vector<float> alignedOriginal(compareLength);
    std::vector<float> alignedProcessed(compareLength);
    
    for (size_t i = 0; i < compareLength; ++i) {
        alignedOriginal[i] = original[i];
        alignedProcessed[i] = (i + latencyCompensation < processed.size()) ? 
                              processed[i + latencyCompensation] : 0.0f;
    }
    
    // Calculate basic metrics
    metrics.inputRms = calculateRMS(alignedOriginal);
    metrics.outputRms = calculateRMS(alignedProcessed);
    metrics.peakInput = calculatePeak(alignedOriginal);
    metrics.peakOutput = calculatePeak(alignedProcessed);
    
    // Calculate error signal
    std::vector<float> error(compareLength);
    float maxError = 0.0f;
    for (size_t i = 0; i < compareLength; ++i) {
        error[i] = alignedOriginal[i] - alignedProcessed[i];
        float absError = std::abs(error[i]);
        if (absError > maxError) maxError = absError;
    }
    
    metrics.rmsError = calculateRMS(error);
    metrics.peakError = maxError;
    metrics.snrDb = calculateSNR(alignedOriginal, error);
    metrics.correlation = calculateCorrelation(alignedOriginal, alignedProcessed);
    metrics.samplesCompared = compareLength;
    
    // Calculate stability metrics on the processed output
    // Use 100ms windows for stability analysis
    int stabilityWindow = m_sampleRate / 10; // 100ms window
    metrics.amplitudeVarianceDb = calculateAmplitudeStability(alignedProcessed, stabilityWindow);
    metrics.amplitudeMaxDeviationDb = calculateAmplitudeMaxDeviation(alignedProcessed, stabilityWindow);
    metrics.frequencyVarianceHz = calculateFrequencyStability(alignedProcessed, stabilityWindow);
    
    return metrics;
}

float QualityMetrics::calculateRMS(const std::vector<float>& buffer) const {
    if (buffer.empty()) return 0.0f;
    
    double sum = 0.0;
    for (float sample : buffer) {
        sum += sample * sample;
    }
    return static_cast<float>(std::sqrt(sum / buffer.size()));
}

float QualityMetrics::calculatePeak(const std::vector<float>& buffer) const {
    if (buffer.empty()) return 0.0f;
    
    float peak = 0.0f;
    for (float sample : buffer) {
        float abs = std::abs(sample);
        if (abs > peak) peak = abs;
    }
    return peak;
}

float QualityMetrics::calculateSNR(const std::vector<float>& signal,
                                   const std::vector<float>& noise) const {
    float signalRms = calculateRMS(signal);
    float noiseRms = calculateRMS(noise);
    
    if (noiseRms < 1e-10f) return 120.0f; // Essentially perfect
    if (signalRms < 1e-10f) return -120.0f; // No signal
    
    return 20.0f * std::log10(signalRms / noiseRms);
}

float QualityMetrics::calculateCorrelation(const std::vector<float>& a,
                                           const std::vector<float>& b) const {
    if (a.size() != b.size() || a.empty()) return 0.0f;
    
    size_t n = a.size();
    
    // Calculate means
    double meanA = std::accumulate(a.begin(), a.end(), 0.0) / n;
    double meanB = std::accumulate(b.begin(), b.end(), 0.0) / n;
    
    // Calculate correlation
    double numerator = 0.0;
    double sumSqA = 0.0;
    double sumSqB = 0.0;
    
    for (size_t i = 0; i < n; ++i) {
        double diffA = a[i] - meanA;
        double diffB = b[i] - meanB;
        numerator += diffA * diffB;
        sumSqA += diffA * diffA;
        sumSqB += diffB * diffB;
    }
    
    double denominator = std::sqrt(sumSqA * sumSqB);
    if (denominator < 1e-10) return 0.0f;
    
    return static_cast<float>(numerator / denominator);
}

int QualityMetrics::detectLatency(const std::vector<float>& original,
                                  const std::vector<float>& processed,
                                  int maxLatencySamples) const {
    if (original.empty() || processed.empty()) return 0;
    
    // Use cross-correlation to find optimal alignment
    int bestOffset = 0;
    float bestCorrelation = -2.0f;
    
    // Search range
    int searchRange = std::min(maxLatencySamples, static_cast<int>(std::min(original.size(), processed.size()) / 2));
    
    // Subsample for speed (check every 10 samples initially)
    for (int offset = 0; offset < searchRange; offset += 10) {
        float corr = 0.0f;
        int count = 0;
        
        for (size_t i = 0; i < original.size() && (i + offset) < processed.size(); i += 100) {
            corr += original[i] * processed[i + offset];
            count++;
        }
        
        if (count > 0) {
            corr /= count;
            if (corr > bestCorrelation) {
                bestCorrelation = corr;
                bestOffset = offset;
            }
        }
    }
    
    // Fine-tune around best offset
    int fineStart = std::max(0, bestOffset - 20);
    int fineEnd = std::min(searchRange, bestOffset + 20);
    
    for (int offset = fineStart; offset < fineEnd; ++offset) {
        float corr = 0.0f;
        int count = 0;
        
        for (size_t i = 0; i < original.size() && (i + offset) < processed.size(); ++i) {
            corr += original[i] * processed[i + offset];
            count++;
        }
        
        if (count > 0) {
            corr /= count;
            if (corr > bestCorrelation) {
                bestCorrelation = corr;
                bestOffset = offset;
            }
        }
    }
    
    return bestOffset;
}

float QualityMetrics::calculateSpectralError(const SpectralFrame& original,
                                             const SpectralFrame& processed) const {
    if (original.leftBins.size() != processed.leftBins.size()) return 1.0f;
    
    float totalError = 0.0f;
    int count = 0;
    
    for (size_t i = 0; i < original.leftBins.size(); ++i) {
        float origMag = original.leftBins[i].magnitude + original.rightBins[i].magnitude;
        float procMag = processed.leftBins[i].magnitude + processed.rightBins[i].magnitude;
        
        if (origMag > 1e-10f) {
            float error = std::abs(origMag - procMag) / origMag;
            totalError += error;
            count++;
        }
    }
    
    return (count > 0) ? totalError / count : 0.0f;
}

float QualityMetrics::calculatePhaseError(const SpectralFrame& original,
                                          const SpectralFrame& processed) const {
    if (original.leftBins.size() != processed.leftBins.size()) return static_cast<float>(M_PI);
    
    float totalError = 0.0f;
    int count = 0;
    
    for (size_t i = 0; i < original.leftBins.size(); ++i) {
        // Only consider bins with significant magnitude
        float origMag = original.leftBins[i].magnitude;
        if (origMag > 1e-6f) {
            float phaseDiff = original.leftBins[i].phase - processed.leftBins[i].phase;
            
            // Wrap to [-π, π]
            while (phaseDiff > M_PI) phaseDiff -= 2.0f * static_cast<float>(M_PI);
            while (phaseDiff < -M_PI) phaseDiff += 2.0f * static_cast<float>(M_PI);
            
            totalError += std::abs(phaseDiff);
            count++;
        }
    }
    
    return (count > 0) ? totalError / count : 0.0f;
}

float QualityMetrics::calculateAmplitudeStability(const std::vector<float>& buffer,
                                                   int windowSizeSamples) const {
    if (buffer.empty() || windowSizeSamples <= 0) return 0.0f;
    
    // Calculate RMS for each window
    std::vector<float> windowRmsDb;
    size_t numWindows = buffer.size() / windowSizeSamples;
    
    if (numWindows < 2) return 0.0f;
    
    for (size_t w = 0; w < numWindows; ++w) {
        size_t start = w * windowSizeSamples;
        size_t end = start + windowSizeSamples;
        
        double sum = 0.0;
        for (size_t i = start; i < end && i < buffer.size(); ++i) {
            sum += buffer[i] * buffer[i];
        }
        float rms = static_cast<float>(std::sqrt(sum / windowSizeSamples));
        float rmsDb = (rms > 1e-10f) ? 20.0f * std::log10(rms) : -120.0f;
        windowRmsDb.push_back(rmsDb);
    }
    
    // Calculate variance of windowed RMS values
    double mean = std::accumulate(windowRmsDb.begin(), windowRmsDb.end(), 0.0) / windowRmsDb.size();
    double variance = 0.0;
    for (float val : windowRmsDb) {
        double diff = val - mean;
        variance += diff * diff;
    }
    variance /= windowRmsDb.size();
    
    return static_cast<float>(std::sqrt(variance)); // Return standard deviation in dB
}

float QualityMetrics::calculateAmplitudeMaxDeviation(const std::vector<float>& buffer,
                                                      int windowSizeSamples) const {
    if (buffer.empty() || windowSizeSamples <= 0) return 0.0f;
    
    // Calculate RMS for each window
    std::vector<float> windowRmsDb;
    size_t numWindows = buffer.size() / windowSizeSamples;
    
    if (numWindows < 2) return 0.0f;
    
    for (size_t w = 0; w < numWindows; ++w) {
        size_t start = w * windowSizeSamples;
        size_t end = start + windowSizeSamples;
        
        double sum = 0.0;
        for (size_t i = start; i < end && i < buffer.size(); ++i) {
            sum += buffer[i] * buffer[i];
        }
        float rms = static_cast<float>(std::sqrt(sum / windowSizeSamples));
        float rmsDb = (rms > 1e-10f) ? 20.0f * std::log10(rms) : -120.0f;
        windowRmsDb.push_back(rmsDb);
    }
    
    // Calculate mean and find max deviation
    double mean = std::accumulate(windowRmsDb.begin(), windowRmsDb.end(), 0.0) / windowRmsDb.size();
    float maxDev = 0.0f;
    for (float val : windowRmsDb) {
        float dev = std::abs(val - static_cast<float>(mean));
        if (dev > maxDev) maxDev = dev;
    }
    
    return maxDev;
}

float QualityMetrics::calculateFrequencyStability(const std::vector<float>& buffer,
                                                   int windowSizeSamples) const {
    if (buffer.empty() || windowSizeSamples <= 0) return 0.0f;
    
    // Use zero-crossing rate as a proxy for frequency
    // Alternative would be spectral centroid but that requires FFT
    std::vector<float> windowFreqEstimate;
    size_t numWindows = buffer.size() / windowSizeSamples;
    
    if (numWindows < 2) return 0.0f;
    
    for (size_t w = 0; w < numWindows; ++w) {
        size_t start = w * windowSizeSamples;
        size_t end = start + windowSizeSamples;
        
        int zeroCrossings = 0;
        float prevSample = buffer[start];
        for (size_t i = start + 1; i < end && i < buffer.size(); ++i) {
            if ((prevSample >= 0 && buffer[i] < 0) || (prevSample < 0 && buffer[i] >= 0)) {
                zeroCrossings++;
            }
            prevSample = buffer[i];
        }
        
        // Estimate frequency from zero-crossing rate
        // freq = zeroCrossings * sampleRate / (2 * windowSize)
        float freqEstimate = static_cast<float>(zeroCrossings) * m_sampleRate / (2.0f * windowSizeSamples);
        windowFreqEstimate.push_back(freqEstimate);
    }
    
    // Calculate variance of frequency estimates
    double mean = std::accumulate(windowFreqEstimate.begin(), windowFreqEstimate.end(), 0.0) / windowFreqEstimate.size();
    double variance = 0.0;
    for (float val : windowFreqEstimate) {
        double diff = val - mean;
        variance += diff * diff;
    }
    variance /= windowFreqEstimate.size();
    
    return static_cast<float>(std::sqrt(variance)); // Return standard deviation in Hz
}

std::string QualityMetrics::generateReport(const TestAudioQualityMetrics& metrics) const {
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(3);
    
    ss << "=== Audio Quality Report ===\n";
    ss << "Test: " << metrics.testName << "\n";
    ss << "\n--- Level Metrics ---\n";
    ss << "Input RMS:  " << metrics.inputRms << " (" << (20*std::log10(std::max(metrics.inputRms, 1e-10f))) << " dB)\n";
    ss << "Output RMS: " << metrics.outputRms << " (" << (20*std::log10(std::max(metrics.outputRms, 1e-10f))) << " dB)\n";
    ss << "Peak Input:  " << metrics.peakInput << "\n";
    ss << "Peak Output: " << metrics.peakOutput << "\n";
    
    ss << "\n--- Error Metrics ---\n";
    ss << "RMS Error:   " << metrics.rmsError << "\n";
    ss << "Peak Error:  " << metrics.peakError << "\n";
    ss << "SNR:         " << metrics.snrDb << " dB\n";
    ss << "Correlation: " << metrics.correlation << "\n";
    
    ss << "\n--- Timing ---\n";
    ss << "Detected Latency: " << metrics.detectedLatencyMs << " ms (" 
       << metrics.detectedLatencySamples << " samples)\n";
    ss << "Samples Compared: " << metrics.samplesCompared << "\n";
    
    ss << "\n--- Stability Metrics ---\n";
    ss << "Amplitude Variance: " << metrics.amplitudeVarianceDb << " dB (std dev)\n";
    ss << "Amplitude Max Dev:  " << metrics.amplitudeMaxDeviationDb << " dB (from mean)\n";
    ss << "Frequency Variance: " << metrics.frequencyVarianceHz << " Hz (std dev)\n";
    
    if (!metrics.testResult.empty()) {
        ss << "\n--- Result ---\n";
        ss << metrics.testResult << "\n";
    }
    
    ss << "============================\n";
    
    return ss.str();
}

bool QualityMetrics::evaluateQuality(const TestAudioQualityMetrics& metrics,
                                     const QualityThresholds& thresholds) const {
    if (metrics.snrDb < thresholds.minSNRDb) return false;
    if (metrics.rmsError > thresholds.maxRMSError) return false;
    if (metrics.correlation < thresholds.minCorrelation) return false;
    if (metrics.detectedLatencyMs > thresholds.maxLatencyMs) return false;
    
    return true;
}

} // namespace avrt
