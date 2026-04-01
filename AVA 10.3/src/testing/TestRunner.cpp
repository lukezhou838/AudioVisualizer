#include "TestRunner.h"
#include "../SpectralProcessor.h"
#include "../HSVEncoder.h"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <sndfile.h>
#define NOMINMAX
#include <Windows.h>
#include <thread>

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
    // 1-9  Original tests (updated to 60 s)
    addTestCase(StandardTests::create1kHzReferenceTest());
    addTestCase(StandardTests::createSineSweepTest());
    addTestCase(StandardTests::createImpulseTest());
    addTestCase(StandardTests::createClickTrackTest());
    addTestCase(StandardTests::createPinkNoiseTest());
    addTestCase(StandardTests::createMultiToneTest());
    addTestCase(StandardTests::createStereoTest());
    addTestCase(StandardTests::createDynamicRangeTest());
    addTestCase(StandardTests::createHSVRoundtripTest());

    // 10-14  Single-tone references
    addTestCase(StandardTests::createSine100HzTest());
    addTestCase(StandardTests::createSine440HzTest());
    addTestCase(StandardTests::createSine5kHzTest());
    addTestCase(StandardTests::createSine10kHzTest());
    addTestCase(StandardTests::createSine250HzTest());

    // 15-16  Additional sweeps
    addTestCase(StandardTests::createSineSweepNarrowTest());
    addTestCase(StandardTests::createLowFreqSweepTest());

    // 17  White noise
    addTestCase(StandardTests::createWhiteNoiseTest());

    // 18-19  Square waves
    addTestCase(StandardTests::createSquareWave440Test());
    addTestCase(StandardTests::createSquareWave100Test());

    // 20-23  Sawtooth & triangle
    addTestCase(StandardTests::createSawtooth440Test());
    addTestCase(StandardTests::createSawtooth100Test());
    addTestCase(StandardTests::createTriangle440Test());
    addTestCase(StandardTests::createTriangle100Test());

    // 24-25  AM modulation
    addTestCase(StandardTests::createAM1kTest());
    addTestCase(StandardTests::createAM440Test());

    // 26-27  FM modulation
    addTestCase(StandardTests::createFM1kTest());
    addTestCase(StandardTests::createFM440Test());

    // 28-29  Harmonic series
    addTestCase(StandardTests::createHarmonicSeries100Test());
    addTestCase(StandardTests::createHarmonicSeries440Test());

    // 30-31  Major chords
    addTestCase(StandardTests::createMajorChord261Test());
    addTestCase(StandardTests::createMajorChord440Test());

    // 32-36  Formant vowels
    addTestCase(StandardTests::createFormantATest());
    addTestCase(StandardTests::createFormantETest());
    addTestCase(StandardTests::createFormantITest());
    addTestCase(StandardTests::createFormantOTest());
    addTestCase(StandardTests::createFormantUTest());

    // 37-38  Drum patterns
    addTestCase(StandardTests::createDrumPattern120Test());
    addTestCase(StandardTests::createDrumPattern80Test());

    // 39-40  Bass lines
    addTestCase(StandardTests::createBassLine100Test());
    addTestCase(StandardTests::createBassLine60Test());

    // 41-42  Pad textures
    addTestCase(StandardTests::createPadTexture440Test());
    addTestCase(StandardTests::createPadTexture220Test());

    // 43  Multi-tone close spacing
    addTestCase(StandardTests::createMultiToneCloseTest());

    // 44-50  Visual source tests
    addTestCase(StandardTests::createConstantToneVisual1kTest());
    addTestCase(StandardTests::createConstantToneVisual440Test());
    addTestCase(StandardTests::createConstantToneVisual100Test());
    addTestCase(StandardTests::createMovingFreqVisualTest());
    addTestCase(StandardTests::createPulsingAmpVisualTest());
    addTestCase(StandardTests::createGradientImageTest());
    addTestCase(StandardTests::createStripedImageTest());
    
    // 51-60  Stability & noise floor diagnostic tests
    addTestCase(StandardTests::createSilenceNoiseFloorTest());
    addTestCase(StandardTests::createAmplitudeStability1kTest());
    addTestCase(StandardTests::createAmplitudeStability100HzTest());
    addTestCase(StandardTests::createAmplitudeStability5kHzTest());
    addTestCase(StandardTests::createFrequencyStability440Test());
    addTestCase(StandardTests::createFrequencyStability1kTest());
    addTestCase(StandardTests::createConstantAmpSweepTest());
    addTestCase(StandardTests::createPhaseAccumulatorTest());
    addTestCase(StandardTests::createAmplitudeNormalizationTest());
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

// Read WAV file into interleaved stereo buffer
static std::vector<float> readWavFile(const std::string& path) {
    SF_INFO info{};
    SNDFILE* file = sf_open(path.c_str(), SFM_READ, &info);
    if (!file) {
        std::cerr << "[TestRunner] Cannot open WAV file: " << path << "\n";
        return {};
    }
    
    std::vector<float> interleaved(info.frames * info.channels);
    sf_count_t read = sf_readf_float(file, interleaved.data(), info.frames);
    sf_close(file);
    
    if (read <= 0) {
        return {};
    }
    
    // If mono, duplicate to stereo
    if (info.channels == 1) {
        std::vector<float> stereo(read * 2);
        for (sf_count_t i = 0; i < read; ++i) {
            stereo[i * 2] = interleaved[i];
            stereo[i * 2 + 1] = interleaved[i];
        }
        return stereo;
    }
    
    // If already stereo (or more), take first 2 channels
    if (info.channels >= 2) {
        std::vector<float> stereo(read * 2);
        for (sf_count_t i = 0; i < read; ++i) {
            stereo[i * 2] = interleaved[i * info.channels];
            stereo[i * 2 + 1] = interleaved[i * info.channels + 1];
        }
        return stereo;
    }
    
    return interleaved;
}

// Helper to generate signal based on test case config
// (audio-based types only; visual types handled in runVisualSourceTest)
static bool isVisualSourceTest(TestSignalType t) {
    switch (t) {
        case TestSignalType::ConstantToneVisual:
        case TestSignalType::MovingFreqVisual:
        case TestSignalType::PulsingAmpVisual:
        case TestSignalType::StillImageDecode:
        case TestSignalType::MovingImageDecode:
        case TestSignalType::GradientImageDecode:
        case TestSignalType::StripedImageDecode:
        case TestSignalType::RandomImageDecode:
            return true;
        default:
            return false;
    }
}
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
        
        case TestSignalType::SawtoothWave:
            return m_signalGenerator->generateSawtoothWave(cfg.durationSeconds, cfg.frequency, cfg.amplitude);
        
        case TestSignalType::TriangleWave:
            return m_signalGenerator->generateTriangleWave(cfg.durationSeconds, cfg.frequency, cfg.amplitude);
        
        case TestSignalType::AMModulated:
            return m_signalGenerator->generateAMModulated(
                cfg.durationSeconds, cfg.frequency, cfg.clickRate, 0.8f, cfg.amplitude);
        
        case TestSignalType::FMModulated:
            return m_signalGenerator->generateFMModulated(
                cfg.durationSeconds, cfg.frequency, cfg.startFrequency, 3.0f, cfg.amplitude);
        
        case TestSignalType::HarmonicSeries:
            return m_signalGenerator->generateHarmonicSeries(
                cfg.durationSeconds, cfg.frequency, 20, -3.0f, cfg.amplitude);
        
        case TestSignalType::MajorChord:
            return m_signalGenerator->generateMajorChord(cfg.durationSeconds, cfg.frequency, cfg.amplitude);
        
        case TestSignalType::FormantVowel:
            return m_signalGenerator->generateFormantVowel(
                cfg.durationSeconds, cfg.frequency, static_cast<int>(cfg.clickRate), cfg.amplitude);
        
        case TestSignalType::DrumPattern:
            return m_signalGenerator->generateDrumPattern(cfg.durationSeconds, cfg.clickRate, cfg.amplitude);
        
        case TestSignalType::BassLine:
            return m_signalGenerator->generateBassLine(cfg.durationSeconds, cfg.frequency, cfg.amplitude);
        
        case TestSignalType::PadTexture:
            return m_signalGenerator->generatePadTexture(cfg.durationSeconds, cfg.frequency, cfg.amplitude);
        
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
        // ── Visual-source tests use a separate processing path ──────
        if (isVisualSourceTest(test.signalType)) {
            result = runVisualSourceTest(test, nullptr);
            auto endTime = std::chrono::high_resolution_clock::now();
            result.durationMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
            if (m_verbose) {
                std::cout << "  " << (result.passed ? "PASSED" : "FAILED")
                          << " (RMS=" << std::fixed << std::setprecision(4) << result.metrics.outputRms << ")"
                          << std::endl;
            }
            return result;
        }
        
        // ── Audio roundtrip tests ───────────────────────────────────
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
            if (result.metrics.rmsError > test.thresholds.maxRMSError) {
                ss << "RMSerr=" << result.metrics.rmsError << " (max=" << test.thresholds.maxRMSError << ") ";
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

// ========================================================================
// Visual-source test infrastructure
// ========================================================================

std::vector<float> TestRunner::processVisualThroughPipeline(
        VisualFrameGenerator generator, float durationSeconds)
{
    SpectralConfig config = getPresetConfig(m_preset);
    int hopSize = config.hopSize;
    const int imageSize = 512;

    SpectralProcessor synthProc;
    if (!synthProc.initialize(config.fftSize, config.hopSize, m_sampleRate))
        return {};
    synthProc.setLimiterMode(0);

    EncodingParams params;
    params.binsPerRow       = 8;
    params.minFreq          = 0.0f;
    params.maxFreq          = 20000.0f;
    params.minDb            = -120.0f;
    params.maxDb            = 0.0f;
    params.useLogFrequency  = false;
    params.sampleRate       = m_sampleRate;
    params.fftSize          = config.fftSize;
    params.isExternalSource = true;   // external visual source

    std::vector<float> outputLeft, outputRight;
    std::vector<float> tempL(hopSize), tempR(hopSize);

    int totalHops = static_cast<int>(durationSeconds * m_sampleRate / hopSize);
    std::vector<float> pixels(imageSize * imageSize * 4, 0.0f);

    for (int hop = 0; hop < totalHops; ++hop) {
        float t = static_cast<float>(hop) * hopSize / m_sampleRate;
        generator(pixels.data(), imageSize, imageSize, t);

        synthProc.decodeVisualAndSetFrame(
            pixels.data(), imageSize, imageSize, params);

        int popped = synthProc.popSamples(tempL.data(), tempR.data(), hopSize);
        for (int i = 0; i < popped; ++i) {
            outputLeft.push_back(tempL[i]);
            outputRight.push_back(tempR[i]);
        }
    }

    // Drain remaining
    for (int d = 0; d < 16; ++d) {
        int popped = synthProc.popSamples(tempL.data(), tempR.data(), hopSize);
        if (popped == 0) break;
        for (int i = 0; i < popped; ++i) {
            outputLeft.push_back(tempL[i]);
            outputRight.push_back(tempR[i]);
        }
    }

    std::vector<float> output(outputLeft.size() * 2);
    for (size_t i = 0; i < outputLeft.size(); ++i) {
        output[i * 2]     = outputLeft[i];
        output[i * 2 + 1] = outputRight[i];
    }
    return output;
}

TestResult TestRunner::runVisualSourceTest(const TestCase& test, VisualFrameGenerator /*userGen*/) {
    TestResult result;
    result.testName = test.name;

    const float targetFreq = test.signalConfig.frequency;
    const float duration   = test.signalConfig.durationSeconds;

    // Build a VisualFrameGenerator based on the test signal type
    // HSVEncoder helpers: freqToHue, ampToSaturation, phaseToValue
    EncodingParams encP;
    encP.minFreq = 0.0f;  encP.maxFreq = 20000.0f;
    encP.minDb = -120.0f;  encP.maxDb = 0.0f;
    encP.useLogFrequency = false;

    auto fillConstantTone = [&](float* px, int w, int h, float /*t*/) {
        float hue = HSVEncoder::freqToHue(targetFreq, encP);
        float sat = HSVEncoder::ampToSaturation(0.5f, encP);
        float val = HSVEncoder::phaseToValue(0.0f);
        for (int i = 0; i < w * h; ++i) {
            px[i * 4 + 0] = hue;
            px[i * 4 + 1] = sat;
            px[i * 4 + 2] = val;
            px[i * 4 + 3] = 0.5f; // center pan
        }
    };

    auto fillMovingFreq = [&](float* px, int w, int h, float t) {
        // Sweep hue from low to high over duration
        float frac = t / std::max(1.0f, duration);
        float freq = 100.0f + frac * 5000.0f;
        float hue = HSVEncoder::freqToHue(freq, encP);
        float sat = HSVEncoder::ampToSaturation(0.5f, encP);
        float val = HSVEncoder::phaseToValue(0.0f);
        for (int i = 0; i < w * h; ++i) {
            px[i * 4 + 0] = hue;
            px[i * 4 + 1] = sat;
            px[i * 4 + 2] = val;
            px[i * 4 + 3] = 0.5f;
        }
    };

    auto fillPulsingAmp = [&](float* px, int w, int h, float t) {
        float hue = HSVEncoder::freqToHue(targetFreq, encP);
        float ampLin = 0.25f + 0.25f * std::sin(2.0f * 3.14159265f * 0.5f * t); // 0.5 Hz pulse
        float sat = HSVEncoder::ampToSaturation(ampLin, encP);
        float val = HSVEncoder::phaseToValue(0.0f);
        for (int i = 0; i < w * h; ++i) {
            px[i * 4 + 0] = hue;
            px[i * 4 + 1] = sat;
            px[i * 4 + 2] = val;
            px[i * 4 + 3] = 0.5f;
        }
    };

    auto fillGradient = [&](float* px, int w, int h, float /*t*/) {
        // Horizontal gradient: hue varies across X (frequency sweep left-to-right)
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float frac = static_cast<float>(x) / (w - 1);
                float freq = 100.0f + frac * 10000.0f;
                float hue = HSVEncoder::freqToHue(freq, encP);
                float sat = HSVEncoder::ampToSaturation(0.3f, encP);
                int idx = (y * w + x) * 4;
                px[idx + 0] = hue;
                px[idx + 1] = sat;
                px[idx + 2] = 0.5f;
                px[idx + 3] = 0.5f;
            }
        }
    };

    auto fillStriped = [&](float* px, int w, int h, float /*t*/) {
        // Odd rows: 440 Hz at moderate amplitude, even rows: silence
        float hueOn  = HSVEncoder::freqToHue(440.0f, encP);
        float satOn  = HSVEncoder::ampToSaturation(0.5f, encP);
        for (int y = 0; y < h; ++y) {
            bool on = (y % 2 == 0);
            for (int x = 0; x < w; ++x) {
                int idx = (y * w + x) * 4;
                px[idx + 0] = on ? hueOn : 0.0f;
                px[idx + 1] = on ? satOn : 0.0f;
                px[idx + 2] = 0.5f;
                px[idx + 3] = 0.5f;
            }
        }
    };

    VisualFrameGenerator gen;
    switch (test.signalType) {
        case TestSignalType::ConstantToneVisual:  gen = fillConstantTone; break;
        case TestSignalType::MovingFreqVisual:    gen = fillMovingFreq;   break;
        case TestSignalType::PulsingAmpVisual:    gen = fillPulsingAmp;   break;
        case TestSignalType::GradientImageDecode: gen = fillGradient;     break;
        case TestSignalType::StripedImageDecode:  gen = fillStriped;      break;
        default:                                  gen = fillConstantTone; break;
    }

    std::vector<float> output = processVisualThroughPipeline(gen, duration);

    if (output.empty()) {
        result.passed = false;
        result.details = "Visual decode pipeline returned empty result";
        return result;
    }

    if (m_saveWavFiles || test.saveWavFiles) {
        ensureOutputPath();
        writeWavFile(getTestOutputPath(test.name, "decoded"), output);
    }

    // Evaluate: output must not be silent
    result.metrics.outputRms = m_qualityMetrics->calculateRMS(output);
    float rmsDb = (result.metrics.outputRms > 0.f)
                      ? 20.0f * std::log10(result.metrics.outputRms) : -100.0f;

    bool notSilent = result.metrics.outputRms > 0.001f; // ~-60 dBFS
    bool noNaN = true;
    for (size_t i = 0; i < std::min(output.size(), size_t(4096)); ++i) {
        if (std::isnan(output[i]) || std::isinf(output[i])) { noNaN = false; break; }
    }

    result.passed = notSilent && noNaN;
    result.metrics.snrDb = rmsDb;          // repurpose field for level info
    result.metrics.correlation = noNaN ? 1.0f : 0.0f;

    if (!result.passed) {
        std::ostringstream ss;
        ss << "Visual decode: ";
        if (!notSilent) ss << "output silent (RMS=" << result.metrics.outputRms << ") ";
        if (!noNaN) ss << "NaN/Inf detected ";
        result.details = ss.str();
    }

    if (m_verbose) {
        std::cout << "  Output RMS: " << std::fixed << std::setprecision(4) << result.metrics.outputRms
                  << " (" << std::setprecision(1) << rmsDb << " dB)" << std::endl;
    }

    return result;
}

std::vector<float> TestRunner::processAudioThroughPipeline(const std::vector<float>& input,
                                                          EffectCallback effect) {
    // =========================================================================
    // LIVE PIPELINE TEST - runs through actual AVA 10.3.exe → Spout → TD → Spout
    // REQUIRES: TouchDesigner running with Spout In (AVA 10.3) → Out (AVA 10.3_Return)
    // =========================================================================
    
    // Determine paths
    std::filesystem::path exePath = std::filesystem::current_path() / "AVA 10.3.exe";
    if (!std::filesystem::exists(exePath)) {
        exePath = std::filesystem::current_path().parent_path().parent_path() / "build" / "Release" / "AVA 10.3.exe";
    }
    if (!std::filesystem::exists(exePath)) {
        std::cerr << "[TestRunner] ERROR: Cannot find AVA 10.3.exe\n";
        std::cerr << "  Tried: " << std::filesystem::current_path() / "AVA 10.3.exe" << "\n";
        return {};
    }
    
    ensureOutputPath();
    
    // Generate unique file names for this test
    auto timestamp = std::chrono::system_clock::now().time_since_epoch().count();
    std::string inputFile = m_outputPath + "/test_input_" + std::to_string(timestamp) + ".wav";
    std::string outputFile = m_outputPath + "/test_output_" + std::to_string(timestamp) + ".wav";
    
    // Write input audio to WAV file
    if (!writeWavFile(inputFile, input)) {
        std::cerr << "[TestRunner] ERROR: Failed to write input WAV file: " << inputFile << "\n";
        return {};
    }
    
    // Calculate duration in seconds (add 2 seconds buffer for pipeline latency)
    float durationSec = static_cast<float>(input.size() / 2) / m_sampleRate + 2.0f;
    
    // Build command line - using LIVE Spout pipeline, NO bypass
    std::ostringstream cmdLine;
    cmdLine << "\"" << exePath.string() << "\"";
    cmdLine << " --audio-file \"" << inputFile << "\"";
    cmdLine << " --record \"" << outputFile << "\"";
    // REMOVED --headless so GUI is visible during tests
    cmdLine << " --duration " << std::fixed << std::setprecision(1) << durationSec;
    // Use Spout transport (default) - NO --bypass-all, NO --bypass-spout
    cmdLine << " --transport spout";
    
    if (m_verbose) {
        std::cout << "  [LIVE] Launching: " << cmdLine.str() << "\n";
        std::cout << "  [LIVE] Waiting for Spout/TD pipeline...\n";
    }
    
    // Launch AVA 10.3.exe and wait for completion - WITH VISIBLE GUI
    STARTUPINFOA si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOW;  // SHOW window so user can observe
    
    PROCESS_INFORMATION pi = {};
    std::string cmdStr = cmdLine.str();
    
    if (!CreateProcessA(
        nullptr,                    // Application name (use command line)
        cmdStr.data(),              // Command line (mutable)
        nullptr,                    // Process security attributes
        nullptr,                    // Thread security attributes
        FALSE,                      // Inherit handles
        0,                          // Creation flags - no special flags, show window
        nullptr,                    // Environment
        nullptr,                    // Current directory
        &si,                        // Startup info
        &pi                         // Process info
    )) {
        DWORD err = GetLastError();
        std::cerr << "[TestRunner] ERROR: CreateProcess failed with error " << err << "\n";
        std::filesystem::remove(inputFile);
        return {};
    }
    
    // Wait for process to complete (timeout = duration + 30 seconds)
    DWORD timeoutMs = static_cast<DWORD>((durationSec + 30.0f) * 1000.0f);
    DWORD waitResult = WaitForSingleObject(pi.hProcess, timeoutMs);
    
    if (waitResult == WAIT_TIMEOUT) {
        std::cerr << "[TestRunner] ERROR: AVA 10.3.exe timed out after " << timeoutMs / 1000 << " seconds\n";
        std::cerr << "  Is TouchDesigner running with Spout connected?\n";
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        std::filesystem::remove(inputFile);
        return {};
    }
    
    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    
    if (exitCode != 0) {
        std::cerr << "[TestRunner] WARNING: AVA 10.3.exe exited with code " << exitCode << "\n";
    }
    
    // Read the processed output
    if (!std::filesystem::exists(outputFile)) {
        std::cerr << "[TestRunner] ERROR: Output file not created: " << outputFile << "\n";
        std::cerr << "  Spout connection to TouchDesigner may have failed.\n";
        std::filesystem::remove(inputFile);
        return {};
    }
    
    std::vector<float> output = readWavFile(outputFile);
    
    if (output.empty()) {
        std::cerr << "[TestRunner] ERROR: Failed to read output WAV file\n";
    } else if (m_verbose) {
        std::cout << "  [LIVE] Processed " << output.size() / 2 << " frames through live pipeline\n";
    }
    
    // Clean up temp files (keep them if verbose for debugging)
    if (!m_verbose) {
        std::filesystem::remove(inputFile);
        std::filesystem::remove(outputFile);
    }
    
    // Note: effect callback is not used in live pipeline mode
    // The live pipeline tests the ACTUAL transport, not modified signals
    if (effect) {
        std::cerr << "[TestRunner] WARNING: Effect callback ignored in live pipeline mode\n";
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
