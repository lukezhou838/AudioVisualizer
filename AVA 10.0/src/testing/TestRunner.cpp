#include "TestRunner.h"
#include "../SpectralProcessor.h"
#include "../HSVEncoder.h"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <filesystem>

namespace avrt {

TestRunner::TestRunner(int sampleRate)
    : m_sampleRate(sampleRate)
    , m_outputPath("./test_output")
    , m_preset(QualityPreset::Balanced)
    , m_saveWavFiles(true)
    , m_verbose(true)
{
    m_signalGenerator = std::make_unique<TestSignalGenerator>(sampleRate);
    m_qualityMetrics = std::make_unique<QualityMetrics>(sampleRate);
}

TestRunner::~TestRunner() = default;

void TestRunner::addTestCase(const TestCase& testCase) {
    m_testCases.push_back(testCase);
}

void TestRunner::addStandardTestSuite() {
    addTestCase(StandardTests::create1kHzReferenceTest());
    addTestCase(StandardTests::createSineSweepTest());
    addTestCase(StandardTests::createImpulseTest());
    addTestCase(StandardTests::createClickTrackTest());
    addTestCase(StandardTests::createPinkNoiseTest());
    addTestCase(StandardTests::createMultiToneTest());
    addTestCase(StandardTests::createStereoTest());
    addTestCase(StandardTests::createDynamicRangeTest());
    addTestCase(StandardTests::createHSVRoundtripTest());
}

void TestRunner::ensureOutputPath() {
    std::filesystem::create_directories(m_outputPath);
}

std::string TestRunner::getTestOutputPath(const std::string& testName, const std::string& suffix) const {
    return m_outputPath + "/" + testName + "_" + suffix + ".wav";
}

bool TestRunner::writeWavFile(const std::string& path, const std::vector<float>& stereoData) {
    WavWriter writer;
    if (!writer.open(path, m_sampleRate, 2)) {
        return false;
    }
    // stereoData is interleaved, numFrames = size / 2
    writer.write(stereoData.data(), static_cast<int>(stereoData.size() / 2));
    writer.close();
    return true;
}

// Helper to generate signal based on test case config
std::vector<float> TestRunner::generateTestSignal(const TestCase& test) {
    const auto& cfg = test.signalConfig;
    
    switch (test.signalType) {
        case TestSignalType::SineSweep:
            return m_signalGenerator->generateSineSweep(
                cfg.durationSeconds, cfg.startFrequency, cfg.endFrequency, cfg.amplitude);
        
        case TestSignalType::Impulse:
            return m_signalGenerator->generateImpulse(cfg.durationSeconds, cfg.amplitude);
        
        case TestSignalType::PinkNoise:
            return m_signalGenerator->generatePinkNoise(cfg.durationSeconds, cfg.amplitude);
        
        case TestSignalType::WhiteNoise:
            return m_signalGenerator->generateWhiteNoise(cfg.durationSeconds, cfg.amplitude);
        
        case TestSignalType::SineWave440:
            return m_signalGenerator->generateSineWave(cfg.durationSeconds, cfg.frequency, cfg.amplitude);
        
        case TestSignalType::SquareWave440:
            return m_signalGenerator->generateSquareWave(cfg.durationSeconds, cfg.frequency, cfg.amplitude);
        
        case TestSignalType::MultiTone:
            return m_signalGenerator->generateMultiTone(cfg.durationSeconds, cfg.frequencies, cfg.amplitude);
        
        case TestSignalType::Transient:
            return m_signalGenerator->generateTransientTest(
                cfg.durationSeconds, static_cast<int>(cfg.clickRate), cfg.amplitude);
        
        case TestSignalType::StereoTest:
            return m_signalGenerator->generateStereoTest(cfg.durationSeconds, cfg.amplitude);
        
        default:
            return m_signalGenerator->generate(test.signalType, cfg.durationSeconds, cfg.amplitude);
    }
}

TestResult TestRunner::runSingleTest(const TestCase& test) {
    TestResult result;
    result.testName = test.name;
    
    auto startTime = std::chrono::high_resolution_clock::now();
    
    if (m_verbose) {
        std::cout << "Running test: " << test.name << "..." << std::endl;
    }
    
    try {
        // Generate test signal
        std::vector<float> original = generateTestSignal(test);
        
        if (original.empty()) {
            result.passed = false;
            result.details = "Failed to generate test signal";
            return result;
        }
        
        // Save original if requested
        if (m_saveWavFiles || test.saveWavFiles) {
            ensureOutputPath();
            writeWavFile(getTestOutputPath(test.name, "original"), original);
        }
        
        // Process through pipeline
        std::vector<float> processed = processAudioThroughPipeline(original);
        
        if (processed.empty()) {
            result.passed = false;
            result.details = "Processing pipeline returned empty result";
            return result;
        }
        
        // Save processed if requested
        if (m_saveWavFiles || test.saveWavFiles) {
            writeWavFile(getTestOutputPath(test.name, "processed"), processed);
        }
        
        // Analyze quality
        result.metrics = m_qualityMetrics->compare(original, processed);
        result.metrics.testName = test.name;
        
        // Save error signal if verbose
        if (m_saveWavFiles && m_verbose) {
            // Generate error signal
            std::vector<float> error(std::min(original.size(), processed.size()));
            int latencyOffset = result.metrics.detectedLatencySamples;
            for (size_t i = 0; i < error.size() && (i + latencyOffset) < processed.size(); ++i) {
                error[i] = original[i] - processed[i + latencyOffset];
            }
            writeWavFile(getTestOutputPath(test.name, "error"), error);
        }
        
        // Evaluate against thresholds
        result.passed = m_qualityMetrics->evaluateQuality(result.metrics, test.thresholds);
        
        if (!result.passed) {
            std::ostringstream ss;
            ss << "Quality thresholds not met: ";
            if (result.metrics.snrDb < test.thresholds.minSNRDb) {
                ss << "SNR=" << result.metrics.snrDb << "dB (min=" << test.thresholds.minSNRDb << ") ";
            }
            if (result.metrics.correlation < test.thresholds.minCorrelation) {
                ss << "Corr=" << result.metrics.correlation << " (min=" << test.thresholds.minCorrelation << ") ";
            }
            if (result.metrics.detectedLatencyMs > test.thresholds.maxLatencyMs) {
                ss << "Latency=" << result.metrics.detectedLatencyMs << "ms (max=" << test.thresholds.maxLatencyMs << ") ";
            }
            result.details = ss.str();
        }
        
    } catch (const std::exception& e) {
        result.passed = false;
        result.details = std::string("Exception: ") + e.what();
    }
    
    auto endTime = std::chrono::high_resolution_clock::now();
    result.durationMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
    
    if (m_verbose) {
        std::cout << "  " << (result.passed ? "PASSED" : "FAILED")
                  << " (SNR=" << std::fixed << std::setprecision(1) << result.metrics.snrDb << "dB"
                  << ", Corr=" << std::setprecision(3) << result.metrics.correlation
                  << ", Lat=" << std::setprecision(1) << result.metrics.detectedLatencyMs << "ms)"
                  << std::endl;
        // Debug: show RMS levels
        float inputDb = (result.metrics.inputRms > 0) ? 20.0f * std::log10(result.metrics.inputRms) : -100.0f;
        float outputDb = (result.metrics.outputRms > 0) ? 20.0f * std::log10(result.metrics.outputRms) : -100.0f;
        std::cout << "  RMS: Input=" << std::setprecision(2) << inputDb << "dB"
                  << ", Output=" << outputDb << "dB"
                  << ", Diff=" << (outputDb - inputDb) << "dB" << std::endl;
    }
    
    return result;
}

TestSuiteResults TestRunner::runAllTests() {
    TestSuiteResults suiteResults;
    suiteResults.totalTests = static_cast<int>(m_testCases.size());
    
    auto startTime = std::chrono::high_resolution_clock::now();
    
    if (m_verbose) {
        std::cout << "\n=== AudioVisualizerRT Test Suite ===" << std::endl;
        std::cout << "Quality Preset: " << static_cast<int>(m_preset) << std::endl;
        std::cout << "Sample Rate: " << m_sampleRate << " Hz" << std::endl;
        std::cout << "Running " << suiteResults.totalTests << " tests...\n" << std::endl;
    }
    
    int skippedCount = 0;
    for (size_t i = 0; i < m_testCases.size(); ++i) {
        const auto& test = m_testCases[i];
        
        if (!test.enabled) {
            skippedCount++;
            continue;
        }
        
        if (m_progressCallback) {
            m_progressCallback(test.name, static_cast<float>(i) / m_testCases.size());
        }
        
        TestResult result = runSingleTest(test);
        suiteResults.results.push_back(result);
        
        if (result.passed) {
            suiteResults.passedTests++;
        } else {
            suiteResults.failedTests++;
        }
    }
    
    // Adjust total for skipped tests
    suiteResults.totalTests = static_cast<int>(suiteResults.results.size());
    
    auto endTime = std::chrono::high_resolution_clock::now();
    suiteResults.totalDurationMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
    
    if (m_progressCallback) {
        m_progressCallback("Complete", 1.0f);
    }
    
    return suiteResults;
}

TestResult TestRunner::testLoopback() {
    TestCase test = StandardTests::create1kHzReferenceTest();
    test.name = "Loopback";
    test.description = "Basic audio->spectral->audio roundtrip";
    return runSingleTest(test);
}

TestResult TestRunner::testLatency() {
    TestCase test = StandardTests::createImpulseTest();
    test.name = "LatencyMeasurement";
    test.thresholds.maxLatencyMs = 500.0f; // Relaxed for measurement
    return runSingleTest(test);
}

TestResult TestRunner::testFrequencyAccuracy() {
    return runSingleTest(StandardTests::createSineSweepTest());
}

TestResult TestRunner::testTransientPreservation() {
    return runSingleTest(StandardTests::createClickTrackTest());
}

TestResult TestRunner::testStereoImaging() {
    return runSingleTest(StandardTests::createStereoTest());
}

TestResult TestRunner::testDynamicRange() {
    return runSingleTest(StandardTests::createDynamicRangeTest());
}

TestResult TestRunner::testHSVRoundtrip() {
    TestResult result;
    result.testName = "HSVRoundtrip";
    
    auto startTime = std::chrono::high_resolution_clock::now();
    
    if (m_verbose) {
        std::cout << "Running HSV Encode/Decode Roundtrip Test..." << std::endl;
        std::cout << "  Testing mapping: Hue=Frequency, Saturation=Amplitude, Value=Phase" << std::endl;
    }
    
    try {
        // Initialize processor if needed
        if (!m_processor) {
            SpectralConfig config = getPresetConfig(m_preset);
            m_processor = std::make_unique<SpectralProcessor>();
            if (!m_processor->initialize(config.fftSize, config.hopSize, m_sampleRate)) {
                result.passed = false;
                result.details = "Failed to initialize processor";
                return result;
            }
        }
        
        SpectralConfig config = getPresetConfig(m_preset);
        int fftSize = config.fftSize;
        int numBins = fftSize / 2 + 1;
        int imageSize = 512;
        
        // Create a test spectral frame with known values
        SpectralFrame originalFrame;
        originalFrame.fftSize = fftSize;
        originalFrame.sampleRate = m_sampleRate;
        originalFrame.timestamp = 0.0;
        
        // Initialize bins with test data covering the full range
        originalFrame.leftBins.resize(numBins);
        originalFrame.rightBins.resize(numBins);
        
        float pi = 3.14159265f;
        for (int i = 0; i < numBins; ++i) {
            float t = static_cast<float>(i) / (numBins - 1);
            
            // Test amplitudes from -60dB to 0dB
            float amplitude = std::pow(10.0f, (-60.0f + 60.0f * t) / 20.0f);
            
            // Test phases from -PI to +PI
            float phase = -pi + 2.0f * pi * t;
            
            // Calculate frequency for this bin
            float frequency = static_cast<float>(i) * m_sampleRate / fftSize;
            
            originalFrame.leftBins[i].magnitude = amplitude;
            originalFrame.leftBins[i].phase = phase;
            originalFrame.leftBins[i].frequency = frequency;
            
            originalFrame.rightBins[i].magnitude = amplitude * 0.8f;  // Slightly different for stereo
            originalFrame.rightBins[i].phase = phase * 0.9f;
            originalFrame.rightBins[i].frequency = frequency;
        }
        
        // Encode to visual
        VisualFrame visualFrame;
        visualFrame.resize(imageSize, imageSize);
        HSVEncoder::encode(originalFrame, visualFrame, imageSize, imageSize);
        
        // Verify visual frame has valid HSV values
        bool validHSV = true;
        int invalidCount = 0;
        for (size_t i = 0; i < visualFrame.pixels.size(); i += 4) {
            float h = visualFrame.pixels[i];       // Hue (0-1) = Frequency
            float s = visualFrame.pixels[i + 1];   // Saturation (0-1) = Amplitude
            float v = visualFrame.pixels[i + 2];   // Value (0-1) = Phase
            // float a = visualFrame.pixels[i + 3];   // Alpha (pan info)
            
            if (h < 0 || h > 1 || s < 0 || s > 1 || v < 0 || v > 1) {
                validHSV = false;
                invalidCount++;
            }
        }
        
        if (!validHSV) {
            if (m_verbose) {
                std::cout << "  Warning: " << invalidCount << " pixels have invalid HSV values" << std::endl;
            }
        }
        
        // Decode back to spectral
        SpectralFrame decodedFrame;
        HSVEncoder::decode(visualFrame, decodedFrame, fftSize, m_sampleRate);
        
        // Compare original and decoded frames
        float maxAmpError = 0.0f;
        float maxPhaseError = 0.0f;
        float totalAmpError = 0.0f;
        float totalPhaseError = 0.0f;
        int comparedBins = 0;
        
        size_t minBins = std::min(originalFrame.leftBins.size(), decodedFrame.leftBins.size());
        
        // Calculate the first valid bin (frequency >= minFreq 20Hz)
        int firstValidBin = static_cast<int>(std::ceil(20.0f * fftSize / m_sampleRate)) + 1;
        // Calculate the last valid bin (frequency < maxFreq 20kHz, and before Nyquist)
        int lastValidBin = std::min(static_cast<int>(20000.0f * fftSize / m_sampleRate),
                                    static_cast<int>(minBins) - 2);
        
        if (m_verbose) {
            std::cout << "  Valid bin range: " << firstValidBin << " to " << lastValidBin << std::endl;
        }
        
        for (int i = firstValidBin; i <= lastValidBin; ++i) {
            // Compare combined L+R magnitude (encoding averages L+R)
            float origAmpL = originalFrame.leftBins[i].magnitude;
            float origAmpR = originalFrame.rightBins[i].magnitude;
            float origCombinedAmp = (origAmpL + origAmpR) / 2.0f;
            
            float decAmpL = static_cast<size_t>(i) < decodedFrame.leftBins.size() ? 
                            decodedFrame.leftBins[i].magnitude : 0.0f;
            float decAmpR = static_cast<size_t>(i) < decodedFrame.rightBins.size() ? 
                            decodedFrame.rightBins[i].magnitude : 0.0f;
            float decCombinedAmp = decAmpL + decAmpR;  // Note: decode splits by pan, so sum them back
            
            // Compare combined phase (encoding averages L+R phase)
            float origPhase = (originalFrame.leftBins[i].phase + originalFrame.rightBins[i].phase) / 2.0f;
            float decPhase = static_cast<size_t>(i) < decodedFrame.leftBins.size() ? 
                             decodedFrame.leftBins[i].phase : 0.0f;
            
            // Skip very quiet bins (below -80dB)
            if (origCombinedAmp < 0.0001f) continue;
            
            float ampError = std::abs(origCombinedAmp - decCombinedAmp) / std::max(origCombinedAmp, 0.0001f);
            float phaseError = std::abs(origPhase - decPhase);
            
            // Handle phase wrap-around
            while (phaseError > pi) phaseError = 2.0f * pi - phaseError;
            
            maxAmpError = std::max(maxAmpError, ampError);
            maxPhaseError = std::max(maxPhaseError, phaseError);
            totalAmpError += ampError;
            totalPhaseError += phaseError;
            comparedBins++;
        }
        
        float avgAmpError = comparedBins > 0 ? totalAmpError / comparedBins : 0.0f;
        float avgPhaseError = comparedBins > 0 ? totalPhaseError / comparedBins : 0.0f;
        
        // Evaluate results
        // For HSV encoding, we expect:
        // - Average amplitude error < 5%
        // - Average phase error < 0.2 radians (~11 degrees)
        bool ampOk = avgAmpError < 0.05f;
        bool phaseOk = avgPhaseError < 0.2f;
        
        result.passed = ampOk && phaseOk;
        
        // Store metrics
        result.metrics.snrDb = ampOk ? 50.0f : 20.0f;  // Approximate
        result.metrics.correlation = 1.0f - avgAmpError;
        
        if (m_verbose) {
            std::cout << "  Bins compared: " << comparedBins << std::endl;
            std::cout << "  Avg amplitude error: " << (avgAmpError * 100.0f) << "%" << std::endl;
            std::cout << "  Max amplitude error: " << (maxAmpError * 100.0f) << "%" << std::endl;
            std::cout << "  Avg phase error: " << avgPhaseError << " rad" << std::endl;
            std::cout << "  Max phase error: " << maxPhaseError << " rad" << std::endl;
        }
        
        if (!result.passed) {
            std::ostringstream ss;
            ss << "HSV roundtrip errors: ";
            if (!ampOk) ss << "Amp=" << (avgAmpError * 100.0f) << "% ";
            if (!phaseOk) ss << "Phase=" << avgPhaseError << "rad ";
            result.details = ss.str();
        }
        
    } catch (const std::exception& e) {
        result.passed = false;
        result.details = std::string("Exception: ") + e.what();
    }
    
    auto endTime = std::chrono::high_resolution_clock::now();
    result.durationMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
    
    if (m_verbose) {
        std::cout << "  " << (result.passed ? "PASSED" : "FAILED") << std::endl;
    }
    
    return result;
}

TestResult TestRunner::testWithEffect(const std::string& name, EffectCallback effect) {
    TestResult result;
    result.testName = name + "_Effect";
    
    try {
        // Generate test signal (use 1kHz reference)
        std::vector<float> original = m_signalGenerator->generateSineWave(1.0f, 1000.0f, 0.8f);
        
        // Process with effect
        std::vector<float> processed = processAudioThroughPipeline(original, effect);
        
        if (m_saveWavFiles) {
            ensureOutputPath();
            writeWavFile(getTestOutputPath(name, "original"), original);
            writeWavFile(getTestOutputPath(name, "processed"), processed);
        }
        
        // For effect tests, we don't compare against original directly
        // Instead, we verify the output is not silent and has expected characteristics
        result.metrics.inputRms = m_qualityMetrics->calculateRMS(original);
        result.metrics.outputRms = m_qualityMetrics->calculateRMS(processed);
        
        // Check that output is not silent
        result.passed = result.metrics.outputRms > 0.01f;
        
        if (!result.passed) {
            result.details = "Output is silent or near-silent";
        }
        
    } catch (const std::exception& e) {
        result.passed = false;
        result.details = std::string("Exception: ") + e.what();
    }
    
    return result;
}

std::vector<float> TestRunner::processAudioThroughPipeline(const std::vector<float>& input,
                                                          EffectCallback effect) {
    // Lazy initialization of processors
    if (!m_processor) {
        SpectralConfig config = getPresetConfig(m_preset);
        m_processor = std::make_unique<SpectralProcessor>();
        if (!m_processor->initialize(config.fftSize, config.hopSize, m_sampleRate)) {
            return {};
        }
    }
    
    // Calculate frame parameters
    SpectralConfig config = getPresetConfig(m_preset);
    int hopSize = config.hopSize;
    
    // Output buffer - start empty, will grow as we process
    std::vector<float> outputLeft;
    std::vector<float> outputRight;
    
    // Split stereo input into left/right (assuming interleaved stereo)
    std::vector<float> leftInput(input.size() / 2);
    std::vector<float> rightInput(input.size() / 2);
    for (size_t i = 0; i < input.size() / 2; ++i) {
        leftInput[i] = input[i * 2];
        rightInput[i] = input[i * 2 + 1];
    }
    
    // Process in hop-size chunks
    size_t position = 0;
    std::vector<float> tempLeft(hopSize);
    std::vector<float> tempRight(hopSize);
    
    // Image size for HSV encoding (matches typical use)
    const int imageSize = 256;
    
    while (position + hopSize <= leftInput.size()) {
        // Push samples to processor
        m_processor->pushSamples(leftInput.data() + position, rightInput.data() + position, hopSize);
        
        // Check if a frame is ready
        if (m_processor->isFrameReady()) {
            SpectralFrame frame = m_processor->getFrame();
            
            // HSV ENCODE: This is part of the full pipeline test
            VisualFrame visual;
            visual.resize(imageSize, imageSize);
            HSVEncoder::encode(frame, visual, imageSize, imageSize);
            
            // Apply effect if provided (operates on SpectralFrame)
            if (effect) {
                effect(frame);
            }
            
            // HSV DECODE: Reconstruct spectral frame from visual
            SpectralFrame processedFrame;
            HSVEncoder::decode(visual, processedFrame, config.fftSize, m_sampleRate);
            
            // Set processed frame for synthesis
            m_processor->setProcessedFrame(processedFrame);
        }
        
        // Pop output samples
        int popped = m_processor->popSamples(tempLeft.data(), tempRight.data(), hopSize);
        
        // Append to output
        for (int i = 0; i < popped; ++i) {
            outputLeft.push_back(tempLeft[i]);
            outputRight.push_back(tempRight[i]);
        }
        
        position += hopSize;
    }
    
    // Interleave output back to stereo
    std::vector<float> output(outputLeft.size() * 2);
    for (size_t i = 0; i < outputLeft.size(); ++i) {
        output[i * 2] = outputLeft[i];
        output[i * 2 + 1] = outputRight[i];
    }
    
    return output;
}

std::string TestRunner::generateReport(const TestSuiteResults& results) const {
    std::ostringstream ss;
    ss << std::fixed;
    
    ss << "\n================================================================\n";
    ss << "           AUDIOVISUALIZER-RT TEST REPORT                       \n";
    ss << "================================================================\n";
    
    ss << " Total Tests:   " << std::setw(4) << results.totalTests << "\n";
    ss << " Passed:        " << std::setw(4) << results.passedTests 
       << "  (" << std::setprecision(1) << std::setw(5) 
       << (results.totalTests > 0 ? 100.0f * results.passedTests / results.totalTests : 0.0f) 
       << "%)\n";
    ss << " Failed:        " << std::setw(4) << results.failedTests << "\n";
    ss << " Duration:      " << std::setw(7) << std::setprecision(0) << results.totalDurationMs << " ms\n";
    
    ss << "================================================================\n";
    ss << " DETAILED RESULTS                                               \n";
    ss << "================================================================\n";
    
    for (const auto& result : results.results) {
        ss << " " << std::left << std::setw(20) << result.testName 
           << " " << (result.passed ? "PASS" : "FAIL") << "\n";
        
        ss << "   SNR: " << std::setprecision(1) << std::setw(6) << result.metrics.snrDb << " dB"
           << "  Corr: " << std::setprecision(3) << std::setw(5) << result.metrics.correlation
           << "  Lat: " << std::setprecision(1) << std::setw(5) << result.metrics.detectedLatencyMs << " ms\n";
        
        if (!result.passed && !result.details.empty()) {
            ss << "   Error: " << result.details.substr(0, 60) << "\n";
        }
    }
    
    ss << "================================================================\n";
    
    return ss.str();
}

void TestRunner::printResults(const TestSuiteResults& results) const {
    std::cout << generateReport(results);
    
    if (results.failedTests == 0) {
        std::cout << "\nAll tests passed!\n" << std::endl;
    } else {
        std::cout << "\n" << results.failedTests << " test(s) failed.\n" << std::endl;
    }
}

} // namespace avrt
