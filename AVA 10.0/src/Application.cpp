#ifndef NOMINMAX
#define NOMINMAX
#endif
#define _USE_MATH_DEFINES
#include <cmath>
#include "Application.h"
#include <iostream>
#include <fstream>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <cuda_runtime.h>
#include <windows.h>
#include <psapi.h>

namespace avrt {

// ============================================================================
// Resource Monitoring Helpers
// ============================================================================

struct ResourceUsage {
    // GPU
    size_t gpuMemUsed = 0;
    size_t gpuMemTotal = 0;
    float gpuUtilization = 0.0f;
    
    // CPU/RAM
    size_t ramUsed = 0;
    size_t ramTotal = 0;
    float cpuUsage = 0.0f;
    
    // Process-specific
    size_t processRam = 0;
};

static ResourceUsage getResourceUsage() {
    ResourceUsage usage;
    
    // GPU memory via CUDA
    size_t free = 0, total = 0;
    if (cudaMemGetInfo(&free, &total) == cudaSuccess) {
        usage.gpuMemTotal = total;
        usage.gpuMemUsed = total - free;
    }
    
    // System RAM via Windows API
    MEMORYSTATUSEX memInfo;
    memInfo.dwLength = sizeof(MEMORYSTATUSEX);
    if (GlobalMemoryStatusEx(&memInfo)) {
        usage.ramTotal = memInfo.ullTotalPhys;
        usage.ramUsed = memInfo.ullTotalPhys - memInfo.ullAvailPhys;
    }
    
    // Process RAM
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        usage.processRam = pmc.WorkingSetSize;
    }
    
    return usage;
}

static std::string formatBytes(size_t bytes) {
    if (bytes >= 1024ULL * 1024 * 1024) {
        return std::to_string(bytes / (1024ULL * 1024 * 1024)) + "." + 
               std::to_string((bytes / (1024ULL * 1024 * 100)) % 10) + " GB";
    } else if (bytes >= 1024ULL * 1024) {
        return std::to_string(bytes / (1024ULL * 1024)) + " MB";
    } else if (bytes >= 1024) {
        return std::to_string(bytes / 1024) + " KB";
    }
    return std::to_string(bytes) + " B";
}

// ============================================================================
// Parameter Validation
// ============================================================================

struct ParameterAnalysis {
    bool valid = true;
    int numBins = 0;
    int requiredHeight = 0;
    int actualHeight = 0;
    int sectionWidth = 0;
    float visualFrameRate = 0;
    float audioFrameRate = 0;
    std::string warnings;
    std::string errors;
};

static ParameterAnalysis analyzeParameters(int fftSize, int hopSize, int imageWidth, 
                                           int imageHeight, int binsPerRow, int sampleRate) {
    ParameterAnalysis result;
    
    result.numBins = fftSize / 2 + 1;
    result.requiredHeight = (result.numBins + binsPerRow - 1) / binsPerRow;
    result.actualHeight = imageHeight;
    result.sectionWidth = imageWidth / binsPerRow;
    result.audioFrameRate = static_cast<float>(sampleRate) / hopSize;
    result.visualFrameRate = result.audioFrameRate;  // Should match TD frame rate ideally
    
    // Check if image width is divisible by binsPerRow
    if (imageWidth % binsPerRow != 0) {
        result.errors += "ERROR: imageWidth(" + std::to_string(imageWidth) + 
                        ") must be divisible by binsPerRow(" + std::to_string(binsPerRow) + ")\n";
        result.valid = false;
    }
    
    // Check if image height is sufficient
    if (imageHeight < result.requiredHeight) {
        result.errors += "ERROR: imageHeight(" + std::to_string(imageHeight) + 
                        ") < required(" + std::to_string(result.requiredHeight) + 
                        ") for " + std::to_string(result.numBins) + " bins with binsPerRow=" + 
                        std::to_string(binsPerRow) + "\n";
        result.valid = false;
    }
    
    // Check if hop size is reasonable relative to FFT size
    if (hopSize > fftSize) {
        result.warnings += "WARNING: hopSize(" + std::to_string(hopSize) + 
                          ") > fftSize(" + std::to_string(fftSize) + ") - will lose data\n";
    }
    
    // Optimal overlap is typically 50-75% (hop = fftSize/4 to fftSize/2)
    float overlapRatio = 1.0f - static_cast<float>(hopSize) / fftSize;
    if (overlapRatio < 0.5f) {
        result.warnings += "WARNING: Low overlap (" + std::to_string(int(overlapRatio * 100)) + 
                          "%) - recommend hopSize <= fftSize/2 for better quality\n";
    }
    
    // Check section width for pan resolution
    if (result.sectionWidth < 2) {
        result.warnings += "WARNING: sectionWidth=" + std::to_string(result.sectionWidth) + 
                          " - no pan resolution (all mono)\n";
    }
    
    return result;
}

static void printParameterAnalysis(const ParameterAnalysis& analysis, int fftSize, int hopSize,
                                   int imageWidth, int imageHeight, int binsPerRow, int sampleRate) {
    std::cout << "\n╔══════════════════════════════════════════════════════════════╗\n";
    std::cout << "║             PARAMETER ANALYSIS FOR LOSSLESS ENCODING         ║\n";
    std::cout << "╠══════════════════════════════════════════════════════════════╣\n";
    
    std::cout << "║ FFT Size:      " << std::setw(6) << fftSize 
              << " → " << std::setw(5) << analysis.numBins << " frequency bins" 
              << std::string(17, ' ') << "║\n";
    
    std::cout << "║ Hop Size:      " << std::setw(6) << hopSize 
              << " → " << std::setw(5) << std::fixed << std::setprecision(1) 
              << analysis.audioFrameRate << " fps visual frame rate" 
              << std::string(10, ' ') << "║\n";
    
    std::cout << "║ Sample Rate:   " << std::setw(6) << sampleRate << " Hz"
              << std::string(37, ' ') << "║\n";
    
    std::cout << "║ Bins/Row:      " << std::setw(6) << binsPerRow 
              << " → requires " << std::setw(4) << analysis.requiredHeight << " rows"
              << std::string(21, ' ') << "║\n";
    
    std::cout << "║ Image Size:    " << std::setw(4) << imageWidth << "x" << std::setw(4) << imageHeight
              << " (section width: " << std::setw(3) << analysis.sectionWidth << " px)"
              << std::string(12, ' ') << "║\n";
    
    float freqRes = static_cast<float>(sampleRate) / fftSize;
    float timeRes = 1000.0f * hopSize / sampleRate;
    std::cout << "║ Freq Res:      " << std::setw(6) << std::fixed << std::setprecision(2) 
              << freqRes << " Hz/bin"
              << std::string(33, ' ') << "║\n";
    std::cout << "║ Time Res:      " << std::setw(6) << std::fixed << std::setprecision(2) 
              << timeRes << " ms/frame"
              << std::string(31, ' ') << "║\n";
    
    std::cout << "╠══════════════════════════════════════════════════════════════╣\n";
    
    if (analysis.valid && analysis.warnings.empty()) {
        std::cout << "║ STATUS: ✓ VALID - Parameters are compatible                  ║\n";
    } else if (analysis.valid) {
        std::cout << "║ STATUS: ⚠ VALID with warnings                                ║\n";
    } else {
        std::cout << "║ STATUS: ✗ INVALID - Will likely crash or produce errors      ║\n";
    }
    
    std::cout << "╚══════════════════════════════════════════════════════════════╝\n";
    
    if (!analysis.errors.empty()) {
        std::cout << "\n" << analysis.errors;
    }
    if (!analysis.warnings.empty()) {
        std::cout << "\n" << analysis.warnings;
    }
    std::cout << "\n";
}

Application::Application() = default;

Application::~Application() {
    stop();
}

bool Application::initialize(const ProcessingSettings& settings,
                              int inputDeviceId, int outputDeviceId,
                              const std::string& sendName, const std::string& receiveName) {
    m_settings = settings;
    m_usePhaseVocoder = settings.usePhaseVocoder;       // Set from CLI/config
    m_useMultiResolution = settings.useMultiResolution; // Set from CLI/config
    m_encodingParams.binsPerRow = settings.initialBinsPerRow;  // Set from CLI/config
    m_encodingParams.sampleRate = settings.sampleRate;
    m_encodingParams.fftSize = settings.fftSize;
    m_startTime = std::chrono::steady_clock::now();  // Record app start time for diagnostics
    
    std::cout << "\n=== AudioVisualizerRT-Review ===\n";
    std::cout << "FFT Size: " << settings.fftSize << "\n";
    std::cout << "Hop Size: " << settings.hopSize << "\n";
    std::cout << "Image Size: " << settings.imageWidth << "x" << settings.imageHeight << "\n";
    std::cout << "Frame Rate: " << settings.getFrameRate() << " fps\n";
    std::cout << "Bins Per Row: " << settings.initialBinsPerRow << "\n";
    std::cout << "Phase Vocoder: " << (m_usePhaseVocoder ? "ON" : "OFF") << "\n";
    std::cout << "Multi-Resolution FFT: " << (m_useMultiResolution ? "ON" : "OFF") << "\n";
    std::cout << "Transport: " << (settings.transportMode == 0 ? "SharedMemory" : 
                                   settings.transportMode == 1 ? "Spout" : "Both") << "\n\n";
    
    // Print initial resource usage
    auto resources = getResourceUsage();
    std::cout << "GPU Memory: " << formatBytes(resources.gpuMemUsed) << " / " 
              << formatBytes(resources.gpuMemTotal) << "\n";
    std::cout << "System RAM: " << formatBytes(resources.ramUsed) << " / " 
              << formatBytes(resources.ramTotal) << "\n";
    std::cout << "Process RAM: " << formatBytes(resources.processRam) << "\n\n";
    
    // Initialize audio engine
    m_audioEngine = std::make_unique<AudioEngine>();
    if (!m_audioEngine->initialize(inputDeviceId, outputDeviceId, 
                                    settings.sampleRate, 512)) {
        std::cerr << "Failed to initialize audio engine" << std::endl;
        return false;
    }
    
    // Use the ACTUAL sample rate from the audio device (may differ from requested)
    int actualSampleRate = m_audioEngine->getSampleRate();
    if (actualSampleRate != settings.sampleRate) {
        std::cout << "Note: Using device sample rate " << actualSampleRate 
                  << " Hz (requested " << settings.sampleRate << " Hz)\n";
        m_settings.sampleRate = actualSampleRate;
    }
    
    // Analyze parameters BEFORE initializing spectral processor
    // Use default binsPerRow=8 for analysis
    auto analysis = analyzeParameters(settings.fftSize, settings.hopSize,
                                       settings.imageWidth, settings.imageHeight,
                                       8, m_settings.sampleRate);
    printParameterAnalysis(analysis, settings.fftSize, settings.hopSize,
                           settings.imageWidth, settings.imageHeight,
                           8, m_settings.sampleRate);
    
    if (!analysis.valid) {
        std::cerr << "Parameter validation failed! Attempting to auto-correct...\n";
        // Auto-correct: use required height
        m_settings.imageHeight = analysis.requiredHeight;
        std::cout << "Auto-corrected imageHeight to " << m_settings.imageHeight << "\n";
    }
    
    // Initialize spectral processor (CUDA) with ACTUAL sample rate
    m_spectralProcessor = std::make_unique<SpectralProcessor>();
    if (!m_spectralProcessor->initialize(settings.fftSize, settings.hopSize, 
                                          m_settings.sampleRate,
                                          static_cast<WindowFunction>(settings.windowFunction))) {
        std::cerr << "Failed to initialize spectral processor" << std::endl;
        return false;
    }
    
    // Initialize PhaseVocoder for both channels (stereo)
    // PhaseVocoder improves reconstruction quality by:
    // - Tracking phase continuity across frames
    // - Computing instantaneous frequencies (actual frequency per bin)
    // - Synthesizing smooth phases for artifact-free reconstruction
    m_phaseVocoderL = std::make_unique<PhaseVocoder>();
    m_phaseVocoderR = std::make_unique<PhaseVocoder>();
    if (!m_phaseVocoderL->initialize(settings.fftSize, settings.hopSize, m_settings.sampleRate) ||
        !m_phaseVocoderR->initialize(settings.fftSize, settings.hopSize, m_settings.sampleRate)) {
        std::cerr << "Failed to initialize phase vocoder" << std::endl;
        return false;
    }
    std::cout << "Phase vocoder initialized" << (m_usePhaseVocoder ? " (ACTIVE)" : " (standby)") << std::endl;
    
    // Initialize MultiResolutionFFT with optimal bands
    // Different FFT sizes for different frequency ranges:
    // - Low frequencies: large FFT (8192) for precise pitch
    // - High frequencies: small FFT (1024) for transient response
    m_multiResFFT = std::make_unique<MultiResolutionFFT>();
    m_multiResFFT->addBand(0, 500, 8192, 2048);      // Bass: high freq resolution
    m_multiResFFT->addBand(500, 2000, 4096, 1024);   // Mids: balanced
    m_multiResFFT->addBand(2000, 8000, 2048, 512);   // Highs: faster response
    m_multiResFFT->addBand(8000, 20000, 1024, 256);  // Air: fastest response
    if (!m_multiResFFT->initialize(m_settings.sampleRate)) {
        std::cerr << "Failed to initialize multi-resolution FFT" << std::endl;
        return false;
    }
    std::cout << "Multi-resolution FFT initialized with " << m_multiResFFT->getNumBands() 
              << " bands, " << m_multiResFFT->getTotalBins() << " total bins" 
              << (m_useMultiResolution ? " (ACTIVE)" : " (standby)") << std::endl;
    
    // Initialize shared memory transport
    if (settings.transportMode == 0 || settings.transportMode == 2) {
        m_sharedMemSender = std::make_unique<SharedMemoryTransport>();
        if (!m_sharedMemSender->initializeSender(sendName, settings.imageWidth, settings.imageHeight)) {
            std::cerr << "Failed to initialize shared memory sender" << std::endl;
            // Non-fatal, continue without shared memory
        }
        
        m_sharedMemReceiver = std::make_unique<SharedMemoryTransport>();
        // Receiver will try to connect periodically
    }
    
    // Initialize Spout transport
    if (settings.transportMode == 1 || settings.transportMode == 2) {
        m_spoutTransport = std::make_unique<SpoutTransport>();
        if (!m_spoutTransport->initializeSender(sendName, settings.imageWidth, settings.imageHeight)) {
            std::cerr << "Failed to initialize Spout sender" << std::endl;
        } else {
            // Get the actual sender name (may differ if requested name was taken)
            std::string actualSenderName = m_spoutTransport->getActualSenderName();
            std::cout << "Spout sender active: " << actualSenderName << std::endl;
            
            // For loopback/bypass test, receiver listens to the ACTUAL sender name
            bool useSpoutLoopback = settings.loopbackTest || settings.bypassSpout;
            std::string actualReceiveName = useSpoutLoopback ? actualSenderName : receiveName;
            if (useSpoutLoopback) {
                std::cout << "LOOPBACK MODE: Receiver will listen to own sender: " << actualReceiveName << std::endl;
            }
            
            if (!m_spoutTransport->initializeReceiver(actualReceiveName)) {
                std::cerr << "Failed to initialize Spout receiver" << std::endl;
            } else {
                std::cout << "Spout receiver listening for: " << actualReceiveName << std::endl;
            }
        }
    }
    
    // Initialize display
    if (settings.showSendDisplay || settings.showReceiveDisplay) {
        m_display = std::make_unique<VisualDisplay>();
        if (!m_display->initialize(settings.imageWidth, settings.imageHeight, "AudioVisualizerRT-Review")) {
            std::cerr << "Failed to initialize display (non-fatal)" << std::endl;
            m_display.reset();
        } else {
            m_display->setShowSendDisplay(settings.showSendDisplay);
            m_display->setShowReceiveDisplay(settings.showReceiveDisplay);
            m_display->setUsePhaseVocoder(settings.usePhaseVocoder);  // Initialize from CLI settings
        }
    }
    
    // Initialize frames
    m_sendFrame.resize(settings.imageWidth, settings.imageHeight);
    m_receiveFrame.resize(settings.imageWidth, settings.imageHeight);
    
    // Initialize audio comparison history buffers
    m_inputHistory.resize(HISTORY_SIZE, 0.0f);
    m_outputHistory.resize(HISTORY_SIZE, 0.0f);
    m_historyWritePos = 0;
    
    // Initialize WAV recording if requested
    if (!settings.recordFile.empty()) {
        m_wavWriter = std::make_unique<WavWriter>();
        if (!m_wavWriter->open(settings.recordFile, m_settings.sampleRate, 2)) {
            std::cerr << "Warning: Failed to open WAV recording file: " << settings.recordFile << std::endl;
            m_wavWriter.reset();
        }
    }
    
    // Initialize test signal generator if test signal mode is enabled
    if (settings.useTestSignal) {
        m_useTestSignal = true;
        m_testSignalGen = std::make_unique<TestSignalGenerator>(m_settings.sampleRate);
        
        // Generate test signal for duration of test + 5 seconds buffer
        float signalDuration = std::max(30.0f, settings.testDuration + 5.0f);
        m_testSignalData = m_testSignalGen->generate(settings.testSignalType, 
                                                      signalDuration, 
                                                      settings.testSignalAmplitude);
        m_testSignalReadPos = 0;
        
        std::string signalName;
        switch (settings.testSignalType) {
            case TestSignalType::SineSweep: signalName = "SineSweep"; break;
            case TestSignalType::Impulse: signalName = "Impulse"; break;
            case TestSignalType::PinkNoise: signalName = "PinkNoise"; break;
            case TestSignalType::WhiteNoise: signalName = "WhiteNoise"; break;
            case TestSignalType::SineWave440: signalName = "SineWave440"; break;
            case TestSignalType::SquareWave440: signalName = "SquareWave440"; break;
            case TestSignalType::MultiTone: signalName = "MultiTone"; break;
            case TestSignalType::Transient: signalName = "Transient"; break;
            case TestSignalType::StereoTest: signalName = "StereoTest"; break;
            default: signalName = "Unknown"; break;
        }
        std::cout << "Test Signal Mode: " << signalName << " (" 
                  << signalDuration << "s, amp=" << settings.testSignalAmplitude << ")\n";
    }
    
    // Initialize spectral data logging if enabled
    if (settings.logSpectralData && !settings.spectralLogFile.empty()) {
        m_spectralLog.open(settings.spectralLogFile);
        if (m_spectralLog.is_open()) {
            m_spectralLogActive = true;
            m_logAllBins = settings.logAllBins;
            // Write header with metadata
            m_spectralLog << "# Spectral Data Log\n";
            m_spectralLog << "# FFT Size: " << settings.fftSize << "\n";
            m_spectralLog << "# Hop Size: " << settings.hopSize << "\n";
            m_spectralLog << "# Sample Rate: " << m_settings.sampleRate << "\n";
            m_spectralLog << "# Bins Per Row: " << settings.initialBinsPerRow << "\n";
            m_spectralLog << "# Phase Vocoder: " << (settings.usePhaseVocoder ? "ON" : "OFF") << "\n";
            m_spectralLog << "# Test Signal: " << (settings.useTestSignal ? "YES" : "NO") << "\n";
            m_spectralLog << "# Log All Bins: " << (settings.logAllBins ? "YES" : "NO") << "\n";
            m_spectralLog << "#\n";
            m_spectralLog << "# Format: frame_id,timestamp_ms,latency_ms,type,channel,bin,frequency_hz,magnitude,phase_rad\n";
            m_spectralLog << "# type: I=input(pre-encode), O=output(post-decode)\n";
            std::cout << "Spectral data logging to: " << settings.spectralLogFile << "\n";
        } else {
            std::cerr << "Warning: Failed to open spectral log file: " << settings.spectralLogFile << "\n";
        }
    }
    
    // Initialize sample-level audio logging if enabled
    if (settings.logSampleData && !settings.sampleLogFile.empty()) {
        m_sampleLog.open(settings.sampleLogFile);
        if (m_sampleLog.is_open()) {
            m_sampleLogActive = true;
            m_sampleLogCounter = 0;
            // Write header
            m_sampleLog << "# Sample-Level Audio Log\n";
            m_sampleLog << "# Sample Rate: " << m_settings.sampleRate << "\n";
            m_sampleLog << "# FFT Size: " << settings.fftSize << "\n";
            m_sampleLog << "# Hop Size: " << settings.hopSize << "\n";
            m_sampleLog << "# Phase Vocoder: " << (settings.usePhaseVocoder ? "ON" : "OFF") << "\n";
            m_sampleLog << "# Test Signal: " << (settings.useTestSignal ? "YES" : "NO") << "\n";
            m_sampleLog << "#\n";
            m_sampleLog << "# Format: sample_num,input_L,input_R,output_L,output_R\n";
            std::cout << "Sample-level logging to: " << settings.sampleLogFile << "\n";
        } else {
            std::cerr << "Warning: Failed to open sample log file: " << settings.sampleLogFile << "\n";
        }
    }
    
    // Set audio callback
    m_audioEngine->setCallback([this](const float* input, float* output, int numFrames) {
        audioCallback(input, output, numFrames);
    });
    
    return true;
}

void Application::audioCallback(const float* input, float* output, int numFrames) {
    m_totalCallbacks++;
    
    // Get atomic gain/bypass values (thread-safe)
    float inGain = m_inputGain.load(std::memory_order_relaxed);
    float outGain = m_outputGain.load(std::memory_order_relaxed);
    bool bypass = m_bypassProcessing.load(std::memory_order_relaxed);
    
    // BYPASS MODE: Direct pass-through without processing
    if (bypass) {
        for (int i = 0; i < numFrames * 2; ++i) {
            output[i] = input[i];
        }
        return;
    }
    
    // Push input samples to ring buffer (interleaved stereo) with gain
    // If test signal mode is active, use test signal instead of real input
    for (int i = 0; i < numFrames * 2; ++i) {
        float sample;
        if (m_useTestSignal && !m_testSignalData.empty()) {
            // Inject test signal (loops automatically)
            sample = m_testSignalData[m_testSignalReadPos] * inGain;
            m_testSignalReadPos = (m_testSignalReadPos + 1) % m_testSignalData.size();
        } else {
            sample = input[i] * inGain;
        }
        if (!m_inputRing.push(sample)) {
            m_inputOverruns++;  // Input buffer overflow
        }
    }
    
    // Track ring buffer levels before pop
    int ringAvail = static_cast<int>(m_outputRing.available());
    int currentMin = m_minRingAvail.load();
    int currentMax = m_maxRingAvail.load();
    if (ringAvail < currentMin) m_minRingAvail.store(ringAvail);
    if (ringAvail > currentMax) m_maxRingAvail.store(ringAvail);
    
    // Track underruns
    bool hadUnderrun = false;
    int underrunCount = 0;
    
    // Pop output samples from ring buffer with gain
    float outGainVal = m_outputGain.load(std::memory_order_relaxed);
    for (int i = 0; i < numFrames * 2; ++i) {
        float sample;
        if (!m_outputRing.pop(sample)) {
            output[i] = 0.0f;  // Silence if no data
            hadUnderrun = true;
            underrunCount++;
        } else {
            output[i] = sample * outGainVal;
        }
    }
    
    if (hadUnderrun) {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_startTime).count();
        
        // Check if we're still in the startup grace period
        // Underruns during startup are expected as the processing pipeline initializes
        if (m_inStartupGracePeriod.load(std::memory_order_relaxed)) {
            if (elapsed < STARTUP_GRACE_PERIOD_MS) {
                // During grace period: count separately, don't treat as operational underrun
                m_startupUnderruns++;
            } else {
                // Grace period ended, switch to normal tracking
                m_inStartupGracePeriod.store(false, std::memory_order_relaxed);
                m_outputUnderruns++;
                m_consecutiveUnderruns++;
                m_lastUnderrunTime.store(static_cast<uint64_t>(elapsed));
            }
        } else {
            // Normal operation: track as regular underrun
            m_outputUnderruns++;
            m_consecutiveUnderruns++;
            m_lastUnderrunTime.store(static_cast<uint64_t>(elapsed));
        }
    } else {
        m_consecutiveUnderruns = 0;
        // End grace period early if we start getting clean callbacks
        // This means the pipeline has stabilized
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_startTime).count();
        if (m_inStartupGracePeriod.load(std::memory_order_relaxed) && elapsed > 100) {
            // After 100ms of no underruns, we can end grace period early
            static int cleanCallbackCount = 0;
            cleanCallbackCount++;
            if (cleanCallbackCount > 10) {  // ~20ms of clean audio
                m_inStartupGracePeriod.store(false, std::memory_order_relaxed);
                cleanCallbackCount = 0;
            }
        }
    }
    
    // Store samples for quality comparison (mono mix of stereo)
    for (int i = 0; i < numFrames; ++i) {
        float inputMono = (input[i * 2] + input[i * 2 + 1]) * 0.5f;
        float outputMono = (output[i * 2] + output[i * 2 + 1]) * 0.5f;
        
        m_inputHistory[m_historyWritePos] = inputMono;
        m_outputHistory[m_historyWritePos] = outputMono;
        m_historyWritePos = (m_historyWritePos + 1) % HISTORY_SIZE;
    }
    
    // Log sample-level audio data
    if (m_sampleLogActive && m_sampleLog.is_open()) {
        // Get the ACTUAL input samples (from test signal if enabled)
        for (int i = 0; i < numFrames; ++i) {
            float inL, inR;
            if (m_useTestSignal && !m_testSignalData.empty()) {
                // Calculate what the test signal values were for this sample
                size_t basePos = (m_testSignalReadPos + m_testSignalData.size() - numFrames * 2 + i * 2) % m_testSignalData.size();
                inL = m_testSignalData[basePos] * inGain;
                inR = m_testSignalData[(basePos + 1) % m_testSignalData.size()] * inGain;
            } else {
                inL = input[i * 2] * inGain;
                inR = input[i * 2 + 1] * inGain;
            }
            float outL = output[i * 2];
            float outR = output[i * 2 + 1];
            m_sampleLog << m_sampleLogCounter << ","
                        << inL << "," << inR << ","
                        << outL << "," << outR << "\n";
            m_sampleLogCounter++;
        }
    }
    
    // Write output to WAV file if recording
    if (m_wavWriter && m_wavWriter->isOpen()) {
        m_wavWriter->write(output, numFrames);
    }
}

void Application::processingThread() {
    std::vector<float> leftIn(4096);
    std::vector<float> rightIn(4096);
    std::vector<float> leftOut(4096);
    std::vector<float> rightOut(4096);
    
    std::string receiveName = "AudioVisualizerRT-Review_Return";
    
    while (!m_shouldStop) {
        // Check if we should pause for parameter changes (race condition prevention)
        if (m_pauseProcessing.load(std::memory_order_acquire)) {
            m_processingActive.store(false, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        m_processingActive.store(true, std::memory_order_release);
        
        auto frameStart = std::chrono::high_resolution_clock::now();
        
        // Collect samples from ring buffer
        // CRITICAL: Don't push more samples than the spectral processor needs
        // for the next frame. Overshooting causes analysis/synthesis hop mismatch
        // which breaks COLA reconstruction (variable analysis hop vs fixed synthesis hop).
        int samplesAvailable = static_cast<int>(m_inputRing.available() / 2);
        int maxPush = m_spectralProcessor->samplesNeeded();
        int samplesToProcess = std::min({samplesAvailable, m_settings.hopSize, maxPush});
        
        // Track audio buffer usage for diagnostics
        m_diagAudioBufferUsed.store(samplesAvailable, std::memory_order_relaxed);
        
        if (samplesToProcess > 0) {
            // Deinterleave and track input peak before FFT
            float inputPeakBeforeFFT = 0.0f;
            for (int i = 0; i < samplesToProcess; ++i) {
                float l, r;
                m_inputRing.pop(l);
                m_inputRing.pop(r);
                leftIn[i] = l;
                rightIn[i] = r;
                // Track peak for diagnostics
                float maxSample = std::max(std::abs(l), std::abs(r));
                if (maxSample > inputPeakBeforeFFT) inputPeakBeforeFFT = maxSample;
            }
            m_diagInputPeakBeforeFFT.store(inputPeakBeforeFFT, std::memory_order_relaxed);
            m_diagInputClipped.store(inputPeakBeforeFFT >= 0.999f, std::memory_order_relaxed);
            
            // Push to spectral processor (always - needed for synthesis)
            m_spectralProcessor->pushSamples(leftIn.data(), rightIn.data(), samplesToProcess);
            
            // Also push to multi-resolution FFT if enabled (for better visualization)
            if (m_useMultiResolution && m_multiResFFT) {
                m_multiResFFT->pushSamples(leftIn.data(), rightIn.data(), samplesToProcess);
            }
        }
        
        // Check if frame is ready
        if (m_spectralProcessor->isFrameReady()) {
            // Track frame timing for spectral logging
            static uint64_t spectralFrameId = 0;
            spectralFrameId++;
            auto frameTimeMs = std::chrono::duration<float, std::milli>(
                std::chrono::high_resolution_clock::now() - frameStart).count();
            
            // Get spectral frame from standard processor (needed for synthesis)
            SpectralFrame spectralFrame = m_spectralProcessor->getFrame();
            
            // Log INPUT spectral data (before encoding)
            if (m_spectralLogActive && m_spectralLog.is_open()) {
                float currentLatencyMs = m_metrics.totalLatencyMs;
                auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::high_resolution_clock::now() - m_startTime).count();
                
                // Log bins (all bins if --log-all-bins, otherwise every 16th)
                size_t binStep = m_logAllBins ? 1 : 16;
                for (size_t bin = 0; bin < spectralFrame.leftBins.size(); bin += binStep) {
                    const auto& leftBin = spectralFrame.leftBins[bin];
                    const auto& rightBin = spectralFrame.rightBins[bin];
                    m_spectralLog << spectralFrameId << "," << timestamp << "," 
                                  << currentLatencyMs << ",I,L," << bin << ","
                                  << leftBin.frequency << "," << leftBin.magnitude << "," 
                                  << leftBin.phase << "\n";
                    m_spectralLog << spectralFrameId << "," << timestamp << "," 
                                  << currentLatencyMs << ",I,R," << bin << ","
                                  << rightBin.frequency << "," << rightBin.magnitude << "," 
                                  << rightBin.phase << "\n";
                }
            }
            
            // ================================================================
            // MULTI-RESOLUTION FFT (if enabled)
            // Uses different FFT sizes for different frequency bands:
            // - Bass (0-500Hz): 8192 samples for precise pitch
            // - Mids (500-2000Hz): 4096 samples balanced
            // - Highs (2000-8000Hz): 2048 samples faster
            // - Air (8000+Hz): 1024 samples for transients
            // ================================================================
            SpectralFrame encodeFrame = spectralFrame;  // Default to standard frame
            float multiResTimeMs = 0.0f;
            
            if (m_useMultiResolution && m_multiResFFT && m_multiResFFT->isFrameReady()) {
                // Use multi-resolution frame for encoding (better visualization)
                encodeFrame = m_multiResFFT->getCombinedFrame();
                multiResTimeMs = m_multiResFFT->getLastProcessTimeMs();
                
                // Debug: Log multi-res stats occasionally
                static int mrDebugCount = 0;
                if (++mrDebugCount % 500 == 1) {
                    std::cout << "MultiResFFT: " << encodeFrame.leftBins.size() << " bins, "
                              << m_multiResFFT->getNumBands() << " bands, "
                              << m_multiResFFT->getEffectiveFrameRate() << " fps"
                              << ", " << multiResTimeMs << "ms\n";
                }
            }
            
            // Store multiRes timing for GUI
            m_diagMultiResTimeMs.store(multiResTimeMs, std::memory_order_relaxed);
            m_diagMultiResEnabled.store(m_useMultiResolution, std::memory_order_relaxed);
            
            // ================================================================
            // PHASE VOCODER ANALYSIS (if enabled)
            // Computes instantaneous frequencies from phase derivatives
            // This gives actual frequency per bin (not just bin center)
            // ================================================================
            size_t numBins = spectralFrame.leftBins.size();
            std::vector<float> magsL(numBins), magsR(numBins);
            std::vector<float> phasesL(numBins), phasesR(numBins);
            
            for (size_t i = 0; i < numBins; ++i) {
                magsL[i] = spectralFrame.leftBins[i].magnitude;
                phasesL[i] = spectralFrame.leftBins[i].phase;
                magsR[i] = spectralFrame.rightBins[i].magnitude;
                phasesR[i] = spectralFrame.rightBins[i].phase;
            }
            
            if (m_usePhaseVocoder && m_phaseVocoderL && m_phaseVocoderR) {
                // Analyze phases to get instantaneous frequencies
                m_phaseVocoderL->analyzePhases(magsL.data(), phasesL.data(), static_cast<int>(numBins));
                m_phaseVocoderR->analyzePhases(magsR.data(), phasesR.data(), static_cast<int>(numBins));
                
                // Debug: Log phase vocoder stats occasionally
                static int pvDebugCount = 0;
                if (++pvDebugCount % 500 == 1) {
                    const auto& instFreqsL = m_phaseVocoderL->getInstantaneousFrequencies();
                    float maxInstFreq = 0.0f, avgInstFreq = 0.0f;
                    int validBins = 0;
                    for (size_t i = 0; i < instFreqsL.size(); ++i) {
                        if (magsL[i] > 0.01f) {  // Only significant bins
                            avgInstFreq += instFreqsL[i];
                            validBins++;
                            if (instFreqsL[i] > maxInstFreq) maxInstFreq = instFreqsL[i];
                        }
                    }
                    if (validBins > 0) avgInstFreq /= validBins;
                    std::cout << "PhaseVocoder: " << validBins << " active bins, maxInstFreq=" 
                              << maxInstFreq << "Hz, avgInstFreq=" << avgInstFreq << "Hz\n";
                }
            }
            
            // Track raw magnitude max and dominant frequency
            float rawMagMax = 0.0f;
            float dominantFreq = 0.0f;
            float dominantMag = 0.0f;
            for (size_t i = 0; i < spectralFrame.leftBins.size(); ++i) {
                float mag = std::max(spectralFrame.leftBins[i].magnitude, spectralFrame.rightBins[i].magnitude);
                if (mag > rawMagMax) rawMagMax = mag;
                if (mag > dominantMag) {
                    dominantMag = mag;
                    dominantFreq = spectralFrame.leftBins[i].frequency;
                }
            }
            m_diagRawMagnitudeMax.store(rawMagMax, std::memory_order_relaxed);
            m_diagDominantFreq.store(dominantFreq, std::memory_order_relaxed);
            // Calculate hue from frequency (0-1 mapping)
            float hue = (dominantFreq > 0.0f) ? std::log2(dominantFreq / 20.0f) / std::log2(20000.0f / 20.0f) : 0.0f;
            hue = std::clamp(hue, 0.0f, 1.0f);
            m_diagDominantHue.store(hue, std::memory_order_relaxed);
            
            // Get encoding params for smoothing
            EncodingParams smoothParams;
            {
                std::lock_guard<std::mutex> encLock(m_encodingMutex);
                smoothParams = m_encodingParams;
            }
            
            // Apply attack/release smoothing to magnitudes
            // Skip smoothing in bypass-all mode - it's a codec accuracy test
            // and smoothing causes systematic amplitude loss during ramp-up
            // (attack IIR takes ~20 frames to converge to 88% of target)
            // (reuse numBins from phase vocoder analysis above)
            if (!m_settings.bypassAll) {
                if (m_smoothedLeftMags.size() != numBins) {
                    m_smoothedLeftMags.resize(numBins, 0.0f);
                    m_smoothedRightMags.resize(numBins, 0.0f);
                }
                
                // Calculate smoothing coefficients (convert 0-1 parameter to exponential decay)
                // Higher value = slower response (more smoothing)
                float attackCoeff = 1.0f - std::min(0.99f, smoothParams.attackSmoothing);
                float releaseCoeff = 1.0f - std::min(0.99f, smoothParams.releaseSmoothing);
                
                for (size_t i = 0; i < numBins; ++i) {
                    // Left channel
                    float newMagL = spectralFrame.leftBins[i].magnitude;
                    float prevMagL = m_smoothedLeftMags[i];
                    float coeff = (newMagL > prevMagL) ? attackCoeff : releaseCoeff;
                    m_smoothedLeftMags[i] = prevMagL + coeff * (newMagL - prevMagL);
                    spectralFrame.leftBins[i].magnitude = m_smoothedLeftMags[i];
                    
                    // Right channel
                    float newMagR = spectralFrame.rightBins[i].magnitude;
                    float prevMagR = m_smoothedRightMags[i];
                    coeff = (newMagR > prevMagR) ? attackCoeff : releaseCoeff;
                    m_smoothedRightMags[i] = prevMagR + coeff * (newMagR - prevMagR);
                    spectralFrame.rightBins[i].magnitude = m_smoothedRightMags[i];
                }
            }
            
            // Track normalized magnitude max after smoothing
            float normMagMax = 0.0f;
            for (size_t i = 0; i < numBins; ++i) {
                float mag = std::max(spectralFrame.leftBins[i].magnitude, spectralFrame.rightBins[i].magnitude);
                if (mag > normMagMax) normMagMax = mag;
            }
            m_diagNormalizedMagnitudeMax.store(normMagMax, std::memory_order_relaxed);
            
            // Debug: Log spectral data stats periodically
            static int debugFrameCount = 0;
            if (++debugFrameCount % 500 == 1) {
                float maxMag = 0.0f;
                int nonZeroBins = 0;
                for (const auto& bin : spectralFrame.leftBins) {
                    if (bin.magnitude > maxMag) maxMag = bin.magnitude;
                    if (bin.magnitude > 1e-8f) nonZeroBins++;
                }
                std::cout << "\nSpectral Debug: " << spectralFrame.leftBins.size() << " bins, "
                          << nonZeroBins << " non-zero, maxMag=" << maxMag << "\n";
            }
            
            // Encode to visual with timing
            {
                auto encodeStart = std::chrono::high_resolution_clock::now();
                
                std::lock_guard<std::mutex> lock(m_frameMutex);
                
                // Get current encoding params (protected by mutex in main thread)
                EncodingParams params;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    params = m_encodingParams;
                }
                
                HSVEncoder::encode(encodeFrame, m_sendFrame, 
                                   m_settings.imageWidth, m_settings.imageHeight, params);
                
                auto encodeEnd = std::chrono::high_resolution_clock::now();
                float encodeMs = std::chrono::duration<float, std::milli>(encodeEnd - encodeStart).count();
                m_diagEncodeTimeMs.store(encodeMs, std::memory_order_relaxed);
                
                // Track max saturation and dominant hue from encoded frame (scan pixels for HSV)
                float maxSat = 0.0f;
                float dominantHue = 0.0f;
                float maxVal = 0.0f;
                for (size_t i = 0; i < m_sendFrame.pixels.size(); i += 4) {
                    float r = m_sendFrame.pixels[i];
                    float g = m_sendFrame.pixels[i + 1];
                    float b = m_sendFrame.pixels[i + 2];
                    float maxC = std::max({r, g, b});
                    float minC = std::min({r, g, b});
                    float sat = (maxC > 0.001f) ? (maxC - minC) / maxC : 0.0f;
                    if (sat > maxSat) maxSat = sat;
                    
                    // Track pixel with highest value as dominant
                    if (maxC > maxVal && sat > 0.1f) {
                        maxVal = maxC;
                        // Calculate hue from RGB
                        float delta = maxC - minC;
                        if (delta > 0.001f) {
                            if (maxC == r) {
                                dominantHue = (g - b) / delta;
                                if (dominantHue < 0) dominantHue += 6.0f;
                            } else if (maxC == g) {
                                dominantHue = 2.0f + (b - r) / delta;
                            } else {
                                dominantHue = 4.0f + (r - g) / delta;
                            }
                            dominantHue /= 6.0f;  // Normalize to 0-1
                        }
                    }
                }
                m_diagMaxSaturation.store(maxSat, std::memory_order_relaxed);
                m_diagSentDominantHue.store(dominantHue, std::memory_order_relaxed);
                m_diagSentDominantSaturation.store(maxSat, std::memory_order_relaxed);
                
                // TD Clipping Prevention: Calculate headroom warning
                // Headroom = how close to clipping (0 = safe, 1 = clipping)
                float headroom = std::max(0.0f, (maxSat - 0.8f) / 0.2f);  // Warning starts at 80%
                m_diagHeadroomWarning.store(headroom, std::memory_order_relaxed);
                m_diagHeadroomAlert.store(maxSat > 0.95f, std::memory_order_relaxed);
                
                // Debug: Count non-zero pixels
                if (debugFrameCount % 500 == 1) {
                    int nonZeroPixels = 0;
                    float maxPixelVal = 0.0f;
                    for (size_t i = 0; i < m_sendFrame.pixels.size(); i += 4) {
                        float r = m_sendFrame.pixels[i];
                        float g = m_sendFrame.pixels[i + 1];
                        float b = m_sendFrame.pixels[i + 2];
                        if (r > 0.001f || g > 0.001f || b > 0.001f) nonZeroPixels++;
                        float maxC = std::max({r, g, b});
                        if (maxC > maxPixelVal) maxPixelVal = maxC;
                    }
                    std::cout << "Visual Debug: " << m_sendFrame.width << "x" << m_sendFrame.height
                              << ", " << nonZeroPixels << " non-zero pixels, maxVal=" << maxPixelVal << "\n";
                }
            }
            
            // -----------------------------------------------------------------
            // BYPASS TEST MODES
            // -----------------------------------------------------------------
            // bypassAll: Skip all transport, encode->decode directly (codec test)
            // bypassSpout: Spout self-loopback (bypass TD, but use Spout)
            // Normal: Try sharedmem, then Spout, then external return channel
            // -----------------------------------------------------------------
            
            VisualFrame receivedFrame;
            bool received = false;
            
            if (m_settings.bypassAll) {
                // BYPASS ALL TRANSPORT: Internal codec test only
                // Audio -> FFT -> Encode -> Decode -> IFFT -> Audio (no transport)
                // This tests the encode/decode codec + overlap-add synthesis
                received = false;  // Will trigger internalLoopback path below
            }
            else if (m_settings.bypassSpout) {
                // SPOUT SELF-LOOPBACK: Send via Spout, receive our own send
                // This bypasses TouchDesigner but tests Spout GPU memory transfer
                static bool spoutBypassLogged = false;
                if (!spoutBypassLogged) {
                    std::cout << "[BYPASS] Spout self-loopback active: sender->receiver (bypass TD)\n";
                    spoutBypassLogged = true;
                }
                
                if (m_spoutTransport && m_spoutTransport->isSenderConnected()) {
                    m_spoutTransport->sendFrame(m_sendFrame);
                    m_transportStatus.spoutSendConnected = true;
                    m_transportStatus.framesSent++;
                    
                    // Receive from our own sender (requires receiver to listen to sendName)
                    if (m_spoutTransport->receiveFrame(receivedFrame)) {
                        received = true;
                        m_transportStatus.spoutReceiveConnected = true;
                    }
                }
                m_newSendFrame = true;
            }
            else {
                // NORMAL MODE: Send to TD, receive from TD return channel
                auto transportStart = std::chrono::high_resolution_clock::now();
                
                // Send via transports
                if (m_sharedMemSender && m_sharedMemSender->isConnected()) {
                    m_sharedMemSender->sendFrame(m_sendFrame);
                    m_transportStatus.sharedMemConnected = true;
                }
                
                if (m_spoutTransport && m_spoutTransport->isSenderConnected()) {
                    m_spoutTransport->sendFrame(m_sendFrame);
                    m_transportStatus.spoutSendConnected = true;
                }
                
                m_transportStatus.framesSent++;
                m_newSendFrame = true;
                
                // Try to receive from transports
                // Try shared memory first (lower latency)
                // But don't spam reconnection attempts - only try once per second
                static auto lastShMemAttempt = std::chrono::steady_clock::now();
                if (m_sharedMemReceiver) {
                    auto now = std::chrono::steady_clock::now();
                    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - lastShMemAttempt).count();
                    
                    if (!m_sharedMemReceiver->isConnected() && elapsed >= 1) {
                        m_sharedMemReceiver->initializeReceiver(receiveName);
                        lastShMemAttempt = now;
                    }
                    
                    if (m_sharedMemReceiver->isConnected()) {
                        if (m_sharedMemReceiver->receiveFrame(receivedFrame)) {
                            received = true;
                        }
                    }
                }
                
                // Try Spout
                if (!received && m_spoutTransport) {
                    if (m_spoutTransport->receiveFrame(receivedFrame)) {
                        received = true;
                        m_transportStatus.spoutReceiveConnected = true;
                    }
                }
                
                auto transportEnd = std::chrono::high_resolution_clock::now();
                float transportMs = std::chrono::duration<float, std::milli>(transportEnd - transportStart).count();
                m_diagTransportTimeMs.store(transportMs, std::memory_order_relaxed);
            }
            
            if (received) {
                // Decode visual to spectral
                SpectralFrame processedSpectral;
                
                // Get current encoding params for decode
                EncodingParams params;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    params = m_encodingParams;
                }
                
                HSVEncoder::decode(receivedFrame, processedSpectral, 
                                   m_settings.fftSize, m_settings.sampleRate, params);
                
                // Extract dominant hue/saturation from received frame
                float recvMaxSat = 0.0f;
                float recvDominantHue = 0.0f;
                float recvMaxVal = 0.0f;
                for (size_t i = 0; i < receivedFrame.pixels.size(); i += 4) {
                    float r = receivedFrame.pixels[i];
                    float g = receivedFrame.pixels[i + 1];
                    float b = receivedFrame.pixels[i + 2];
                    float maxC = std::max({r, g, b});
                    float minC = std::min({r, g, b});
                    float sat = (maxC > 0.001f) ? (maxC - minC) / maxC : 0.0f;
                    if (sat > recvMaxSat) recvMaxSat = sat;
                    if (maxC > recvMaxVal && sat > 0.1f) {
                        recvMaxVal = maxC;
                        float delta = maxC - minC;
                        if (delta > 0.001f) {
                            if (maxC == r) {
                                recvDominantHue = (g - b) / delta;
                                if (recvDominantHue < 0) recvDominantHue += 6.0f;
                            } else if (maxC == g) {
                                recvDominantHue = 2.0f + (b - r) / delta;
                            } else {
                                recvDominantHue = 4.0f + (r - g) / delta;
                            }
                            recvDominantHue /= 6.0f;
                        }
                    }
                }
                m_diagReceivedDominantHue.store(recvDominantHue, std::memory_order_relaxed);
                m_diagReceivedDominantSaturation.store(recvMaxSat, std::memory_order_relaxed);
                
                // Calculate output dominant frequency from received hue
                float outputFreq = 20.0f * std::pow(20000.0f / 20.0f, recvDominantHue);
                m_diagOutputDominantFreq.store(outputFreq, std::memory_order_relaxed);
                m_diagOutputDominantHue.store(recvDominantHue, std::memory_order_relaxed);
                
                // ================================================================
                // WARBLE DETECTION - Track magnitude and phase variance over time
                // Warble is caused by AM (amplitude modulation) or FM (frequency modulation)
                // Only measure when there's significant signal to avoid false positives
                // ================================================================
                {
                    // Find the dominant bin from decoded spectrum
                    int dominantBin = 0;
                    float dominantMag = 0.0f;
                    for (size_t i = 1; i < processedSpectral.leftBins.size(); ++i) {
                        float mag = processedSpectral.leftBins[i].magnitude;
                        if (mag > dominantMag) {
                            dominantMag = mag;
                            dominantBin = static_cast<int>(i);
                        }
                    }
                    
                    // Track magnitude variance over a sliding window
                    static std::vector<float> magHistory(32, 0.0f);
                    static std::vector<float> phaseHistory(32, 0.0f);
                    static int histIdx = 0;
                    
                    magHistory[histIdx] = dominantMag;
                    phaseHistory[histIdx] = processedSpectral.leftBins[dominantBin].phase;
                    histIdx = (histIdx + 1) % 32;
                    
                    // Only report warble if there's sufficient signal (>-40dB)
                    const float minMagForWarble = 0.01f;  // ~-40dB
                    float magSum = 0.0f, magSumSq = 0.0f;
                    for (float m : magHistory) { magSum += m; magSumSq += m * m; }
                    float magMean = magSum / 32.0f;
                    
                    if (magMean > minMagForWarble) {
                        float magVar = (magSumSq / 32.0f) - (magMean * magMean);
                        // Normalize variance relative to mean (coefficient of variation)
                        float amIndex = std::sqrt(std::max(0.0f, magVar)) / magMean;
                        m_diagWarbleAM.store(std::min(1.0f, amIndex * 10.0f), std::memory_order_relaxed);
                        m_diagDominantBinMagVar.store(magVar, std::memory_order_relaxed);
                        
                        // Calculate phase derivative variance (FM indicator)
                        float phaseDiffSum = 0.0f;
                        for (int i = 1; i < 32; ++i) {
                            int prev = (histIdx - i + 31) % 32;
                            int curr = (histIdx - i + 1 + 32) % 32;
                            float diff = phaseHistory[curr] - phaseHistory[prev];
                            while (diff > M_PI) diff -= 2.0f * M_PI;
                            while (diff < -M_PI) diff += 2.0f * M_PI;
                            phaseDiffSum += std::abs(diff);
                        }
                        float fmIndex = phaseDiffSum / (31.0f * M_PI);
                        m_diagWarbleFM.store(std::min(1.0f, fmIndex), std::memory_order_relaxed);
                    } else {
                        // No signal - reset warble metrics
                        m_diagWarbleAM.store(0.0f, std::memory_order_relaxed);
                        m_diagWarbleFM.store(0.0f, std::memory_order_relaxed);
                        m_diagDominantBinMagVar.store(0.0f, std::memory_order_relaxed);
                    }
                }
                
                // ================================================================
                // PHASE VOCODER SYNTHESIS (if enabled)
                // Generates smooth phases for artifact-free IFFT reconstruction
                // Uses instantaneous frequencies from analysis phase
                // ================================================================
                if (m_usePhaseVocoder && m_phaseVocoderL && m_phaseVocoderR) {
                    size_t decNumBins = processedSpectral.leftBins.size();
                    std::vector<float> decMagsL(decNumBins), decMagsR(decNumBins);
                    
                    for (size_t i = 0; i < decNumBins; ++i) {
                        decMagsL[i] = processedSpectral.leftBins[i].magnitude;
                        decMagsR[i] = processedSpectral.rightBins[i].magnitude;
                    }
                    
                    // Synthesize phases using instantaneous frequencies from analysis
                    const auto& instFreqsL = m_phaseVocoderL->getInstantaneousFrequencies();
                    const auto& instFreqsR = m_phaseVocoderR->getInstantaneousFrequencies();
                    
                    m_phaseVocoderL->synthesizePhases(decMagsL.data(), instFreqsL.data(), static_cast<int>(decNumBins));
                    m_phaseVocoderR->synthesizePhases(decMagsR.data(), instFreqsR.data(), static_cast<int>(decNumBins));
                    
                    // Apply synthesized phases to spectral frame for reconstruction
                    const auto& synthPhasesL = m_phaseVocoderL->getSynthesizedPhases();
                    const auto& synthPhasesR = m_phaseVocoderR->getSynthesizedPhases();
                    
                    for (size_t i = 0; i < decNumBins && i < synthPhasesL.size(); ++i) {
                        processedSpectral.leftBins[i].phase = synthPhasesL[i];
                        processedSpectral.rightBins[i].phase = synthPhasesR[i];
                    }
                }
                
                // Log OUTPUT spectral data (after decoding)
                if (m_spectralLogActive && m_spectralLog.is_open()) {
                    float currentLatencyMs = m_metrics.totalLatencyMs;
                    auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::high_resolution_clock::now() - m_startTime).count();
                    
                    size_t binStep = m_logAllBins ? 1 : 16;
                    for (size_t bin = 0; bin < processedSpectral.leftBins.size(); bin += binStep) {
                        const auto& leftBin = processedSpectral.leftBins[bin];
                        const auto& rightBin = processedSpectral.rightBins[bin];
                        m_spectralLog << spectralFrameId << "," << timestamp << "," 
                                      << currentLatencyMs << ",O,L," << bin << ","
                                      << leftBin.frequency << "," << leftBin.magnitude << "," 
                                      << leftBin.phase << "\n";
                        m_spectralLog << spectralFrameId << "," << timestamp << "," 
                                      << currentLatencyMs << ",O,R," << bin << ","
                                      << rightBin.frequency << "," << rightBin.magnitude << "," 
                                      << rightBin.phase << "\n";
                    }
                }
                
                // Set for synthesis
                m_spectralProcessor->setProcessedFrame(processedSpectral);
                
                m_transportStatus.framesReceived++;
                
                {
                    std::lock_guard<std::mutex> lock(m_frameMutex);
                    m_receiveFrame = receivedFrame;
                }
                m_newReceiveFrame = true;
            } else if (m_settings.bypassAll || m_settings.internalLoopback) {
                // INTERNAL LOOPBACK: encode -> decode without transport
                // Used when: bypassAll is set (explicit test) OR 
                //            internalLoopback fallback when external receive fails
                SpectralFrame processedSpectral;
                
                EncodingParams params;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    params = m_encodingParams;
                }
                
                // Decode from the visual frame we just encoded
                HSVEncoder::decode(m_sendFrame, processedSpectral, 
                                   m_settings.fftSize, m_settings.sampleRate, params);
                
                // Apply phase vocoder synthesis for internal loopback too
                if (m_usePhaseVocoder && m_phaseVocoderL && m_phaseVocoderR) {
                    size_t decNumBins = processedSpectral.leftBins.size();
                    std::vector<float> decMagsL(decNumBins), decMagsR(decNumBins);
                    
                    for (size_t i = 0; i < decNumBins; ++i) {
                        decMagsL[i] = processedSpectral.leftBins[i].magnitude;
                        decMagsR[i] = processedSpectral.rightBins[i].magnitude;
                    }
                    
                    const auto& instFreqsL = m_phaseVocoderL->getInstantaneousFrequencies();
                    const auto& instFreqsR = m_phaseVocoderR->getInstantaneousFrequencies();
                    
                    m_phaseVocoderL->synthesizePhases(decMagsL.data(), instFreqsL.data(), static_cast<int>(decNumBins));
                    m_phaseVocoderR->synthesizePhases(decMagsR.data(), instFreqsR.data(), static_cast<int>(decNumBins));
                    
                    const auto& synthPhasesL = m_phaseVocoderL->getSynthesizedPhases();
                    const auto& synthPhasesR = m_phaseVocoderR->getSynthesizedPhases();
                    
                    for (size_t i = 0; i < decNumBins && i < synthPhasesL.size(); ++i) {
                        processedSpectral.leftBins[i].phase = synthPhasesL[i];
                        processedSpectral.rightBins[i].phase = synthPhasesR[i];
                    }
                }
                
                // Log OUTPUT spectral data for internal loopback
                if (m_spectralLogActive && m_spectralLog.is_open()) {
                    float currentLatencyMs = m_metrics.totalLatencyMs;
                    auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::high_resolution_clock::now() - m_startTime).count();
                    
                    size_t binStep = m_logAllBins ? 1 : 16;
                    for (size_t bin = 0; bin < processedSpectral.leftBins.size(); bin += binStep) {
                        const auto& leftBin = processedSpectral.leftBins[bin];
                        const auto& rightBin = processedSpectral.rightBins[bin];
                        m_spectralLog << spectralFrameId << "," << timestamp << "," 
                                      << currentLatencyMs << ",O,L," << bin << ","
                                      << leftBin.frequency << "," << leftBin.magnitude << "," 
                                      << leftBin.phase << "\n";
                        m_spectralLog << spectralFrameId << "," << timestamp << "," 
                                      << currentLatencyMs << ",O,R," << bin << ","
                                      << rightBin.frequency << "," << rightBin.magnitude << "," 
                                      << rightBin.phase << "\n";
                    }
                }
                
                m_spectralProcessor->setProcessedFrame(processedSpectral);
                m_transportStatus.framesReceived++;
                
                {
                    std::lock_guard<std::mutex> lock(m_frameMutex);
                    m_receiveFrame = m_sendFrame;  // Show encoded frame as "received"
                }
                m_newReceiveFrame = true;
                
                // Log bypass mode once
                static bool bypassLogged = false;
                if (!bypassLogged && m_settings.bypassAll) {
                    std::cout << "[BYPASS] Internal loopback active: encode->decode (no transport)\n";
                    bypassLogged = true;
                }
            } else {
                // NO TD RECEIVE - Output silence to avoid input bleed-through
                // When waiting for TD, we should NOT decode from m_sendFrame (which contains
                // encoded input audio). Instead, produce silence until TD starts sending.
                SpectralFrame silentSpectral;
                int numBins = m_settings.fftSize / 2 + 1;
                silentSpectral.leftBins.resize(numBins);
                silentSpectral.rightBins.resize(numBins);
                silentSpectral.fftSize = m_settings.fftSize;
                silentSpectral.sampleRate = m_settings.sampleRate;
                
                float freqResolution = static_cast<float>(m_settings.sampleRate) / m_settings.fftSize;
                for (int i = 0; i < numBins; ++i) {
                    float freq = i * freqResolution;
                    silentSpectral.leftBins[i] = {0.0f, 0.0f, freq};
                    silentSpectral.rightBins[i] = {0.0f, 0.0f, freq};
                }
                
                m_spectralProcessor->setProcessedFrame(silentSpectral);
                
                // Update receive frame display with our encoded frame (for visualization)
                {
                    std::lock_guard<std::mutex> lock(m_frameMutex);
                    m_receiveFrame = m_sendFrame;
                }
                m_newReceiveFrame = true;
                
                // Log that we're waiting for TD
                static bool waitingLogged = false;
                if (!waitingLogged) {
                    std::cout << "[INFO] Waiting for TD return channel - outputting silence\n";
                    std::cout << "       Ensure TD is sending to: " << m_settings.bypassSpout 
                              << " or configure receiver name in GUI\n";
                    waitingLogged = true;
                }
            }
        }
        
        // Pop synthesized samples
        int available = m_spectralProcessor->popSamples(leftOut.data(), rightOut.data(), m_settings.hopSize);
        
        // Track audio diagnostics
        static int debugOutputCounter = 0;
        static float maxOutputSample = 0.0f;
        static uint64_t lastReportedUnderruns = 0;
        static uint64_t lastReportedOverruns = 0;
        
        for (int i = 0; i < available; ++i) {
            float maxLR = std::max(std::abs(leftOut[i]), std::abs(rightOut[i]));
            if (maxLR > maxOutputSample) maxOutputSample = maxLR;
        }
        
        // Print audio diagnostics periodically
        if (++debugOutputCounter % 1000 == 0) {
            uint64_t currentUnderruns = m_outputUnderruns.load();
            uint64_t startupUnderruns = m_startupUnderruns.load();
            uint64_t currentOverruns = m_inputOverruns.load();
            uint64_t totalCallbacks = m_totalCallbacks.load();
            int minRing = m_minRingAvail.load();
            int maxRing = m_maxRingAvail.load();
            int currentRing = static_cast<int>(m_outputRing.available());
            uint64_t lastUnderrunMs = m_lastUnderrunTime.load();
            uint64_t consecutiveUnderruns = m_consecutiveUnderruns.load();
            bool inGracePeriod = m_inStartupGracePeriod.load();
            
            // Calculate underrun rate (excluding startup underruns which are expected)
            double underrunRate = totalCallbacks > 0 ? 
                (100.0 * currentUnderruns / totalCallbacks) : 0.0;
            
            std::cout << "\n=== AUDIO DIAGNOSTICS ===\n";
            std::cout << "Ring Buffer: current=" << currentRing 
                      << ", min=" << minRing << ", max=" << maxRing << " samples\n";
            
            // Show startup underruns separately (expected during initialization)
            if (startupUnderruns > 0) {
                std::cout << "Startup underruns: " << startupUnderruns 
                          << " (expected during " << STARTUP_GRACE_PERIOD_MS << "ms grace period)\n";
            }
            
            // Show operational underruns (these are the ones that indicate problems)
            std::cout << "Operational underruns: " << currentUnderruns 
                      << " (+" << (currentUnderruns - lastReportedUnderruns) << " since last)"
                      << ", rate=" << std::fixed << std::setprecision(2) << underrunRate << "%\n";
            std::cout << "Overruns (input): " << currentOverruns 
                      << " (+" << (currentOverruns - lastReportedOverruns) << " since last)\n";
            std::cout << "Total callbacks: " << totalCallbacks << "\n";
            
            if (inGracePeriod) {
                std::cout << "Status: In startup grace period...\n";
            } else if (currentUnderruns > 0) {
                std::cout << "Last underrun: " << lastUnderrunMs << "ms since start";
                if (consecutiveUnderruns > 0) {
                    std::cout << " (ACTIVE: " << consecutiveUnderruns << " consecutive!)";
                }
                std::cout << "\n";
            }
            
            // Health status (based on operational underruns only)
            std::cout << "Status: ";
            if (underrunRate == 0 && currentOverruns == 0) {
                std::cout << "✓ HEALTHY";
                if (startupUnderruns > 0) {
                    std::cout << " (" << startupUnderruns << " startup underruns - normal)";
                }
                std::cout << "\n";
            } else if (underrunRate < 1.0) {
                std::cout << "⚠ MINOR DROPOUTS\n";
            } else if (underrunRate < 5.0) {
                std::cout << "⚠ MODERATE DROPOUTS - consider increasing buffer\n";
            } else {
                std::cout << "✗ SEVERE DROPOUTS - buffer too small or CPU overloaded\n";
            }
            
            // Warble detection metrics
            float amIndex = m_diagWarbleAM.load(std::memory_order_relaxed);
            float fmIndex = m_diagWarbleFM.load(std::memory_order_relaxed);
            float magVar = m_diagDominantBinMagVar.load(std::memory_order_relaxed);
            std::cout << "Warble: AM=" << std::fixed << std::setprecision(3) << amIndex
                      << " FM=" << fmIndex << " (MagVar=" << magVar << ")";
            if (amIndex > 0.3f || fmIndex > 0.3f) {
                std::cout << " ⚠ WARBLE DETECTED";
                if (amIndex > 0.3f) std::cout << " (amplitude modulation)";
                if (fmIndex > 0.3f) std::cout << " (frequency modulation)";
            }
            std::cout << "\n";
            std::cout << "========================\n\n";
            
            lastReportedUnderruns = currentUnderruns;
            lastReportedOverruns = currentOverruns;
            
            // Reset min/max for next period
            m_minRingAvail.store(65536);
            m_maxRingAvail.store(0);
            
            maxOutputSample = 0.0f;
        }
        
        // Push to output ring buffer (interleaved) and track output peaks
        // Use peak-hold: only update if we have new data, decay slowly otherwise
        if (available > 0) {
            float outputPeakL = 0.0f, outputPeakR = 0.0f;
            for (int i = 0; i < available; ++i) {
                if (std::abs(leftOut[i]) > outputPeakL) outputPeakL = std::abs(leftOut[i]);
                if (std::abs(rightOut[i]) > outputPeakR) outputPeakR = std::abs(rightOut[i]);
                m_outputRing.push(leftOut[i]);
                m_outputRing.push(rightOut[i]);
            }
            // Update peaks - take max of new and decayed old
            float oldPeakL = m_diagOutputPeakL.load(std::memory_order_relaxed);
            float oldPeakR = m_diagOutputPeakR.load(std::memory_order_relaxed);
            float decayRate = 0.95f;  // Slow decay for smooth metering
            float newPeakL = std::max(outputPeakL, oldPeakL * decayRate);
            float newPeakR = std::max(outputPeakR, oldPeakR * decayRate);
            m_diagOutputPeakL.store(newPeakL, std::memory_order_relaxed);
            m_diagOutputPeakR.store(newPeakR, std::memory_order_relaxed);
            m_diagOutputClipped.store(std::max(newPeakL, newPeakR) >= 0.999f, std::memory_order_relaxed);
        }
        
        // Calculate processing time
        auto frameEnd = std::chrono::high_resolution_clock::now();
        m_metrics.fftTimeMs = m_spectralProcessor->getLastFFTTimeMs();
        m_metrics.totalLatencyMs = std::chrono::duration<double, std::milli>(frameEnd - frameStart).count();
        
        // Don't spin - sleep a bit
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

void Application::run() {
    if (!m_audioEngine) return;
    
    m_running = true;
    m_shouldStop = false;
    
    // =========================================================================
    // STARTUP UNDERRUN PREVENTION
    // =========================================================================
    // Pre-fill the output ring buffer with silence before starting audio.
    // This prevents underruns during the first few audio callbacks when the
    // processing pipeline hasn't yet produced any output samples.
    //
    // The pre-fill amount should be large enough to cover:
    // - WASAPI buffer latency (~22ms at 48kHz with 1056 sample buffer)
    // - Processing thread startup time
    // - FFT/IFFT pipeline filling time (at least 1 hop's worth of samples)
    // =========================================================================
    
    std::cout << "\n=== Startup Initialization ===\n";
    std::cout << "Pre-filling output buffer with " << RING_BUFFER_PREFILL_SAMPLES 
              << " samples of silence...\n";
    
    // Pre-fill output ring buffer with silence to prevent startup underruns
    for (int i = 0; i < RING_BUFFER_PREFILL_SAMPLES * 2; ++i) {  // *2 for stereo
        m_outputRing.push(0.0f);
    }
    
    std::cout << "Output ring buffer level: " << m_outputRing.available() << " samples\n";
    
    // Reset startup tracking state
    m_inStartupGracePeriod.store(true, std::memory_order_relaxed);
    m_startupUnderruns.store(0, std::memory_order_relaxed);
    m_outputUnderruns.store(0, std::memory_order_relaxed);
    
    // Start processing thread BEFORE audio to allow it to start filling the ring buffer
    m_processThread = std::thread(&Application::processingThread, this);
    
    // Give processing thread a moment to start producing samples
    // This helps ensure the ring buffer has real data, not just silence prefill
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    
    std::cout << "Output ring buffer after processing startup: " 
              << m_outputRing.available() << " samples\n";
    
    // Set the start time just before starting audio for accurate grace period timing
    m_startTime = std::chrono::steady_clock::now();
    
    // Start audio
    m_audioEngine->start();
    
    std::cout << "Audio engine started. Startup grace period: " 
              << STARTUP_GRACE_PERIOD_MS << "ms\n";
    std::cout << "================================\n\n";
    
    std::cout << "Running... Press Ctrl+C to stop\n";
    if (m_settings.testDuration > 0) {
        std::cout << "Duration: " << m_settings.testDuration << " seconds\n";
    }
    if (!m_settings.logFile.empty()) {
        std::cout << "Logging to: " << m_settings.logFile << "\n";
    }
    std::cout << "\n";
    
    // Open CSV log file if specified
    std::ofstream csvLog;
    if (!m_settings.logFile.empty()) {
        csvLog.open(m_settings.logFile);
        if (csvLog.is_open()) {
            csvLog << "timestamp_ms,frames_sent,frames_received,input_peak,fft_time_ms,snr_db,correlation,latency_ms,underruns,overruns,ring_min,ring_max\n";
        } else {
            std::cerr << "Warning: Could not open log file: " << m_settings.logFile << "\n";
        }
    }
    
    // Track test start time for duration-based exit
    auto testStartTime = std::chrono::steady_clock::now();
    
    // Populate device lists in display if available
    if (m_display) {
        GUIState& guiState = m_display->getGUIState();
        guiState.inputDevices = m_audioEngine->getInputDevices();
        guiState.outputDevices = m_audioEngine->getOutputDevices();
        
        std::cout << "Available Input Devices:\n";
        for (size_t i = 0; i < guiState.inputDevices.size(); ++i) {
            std::cout << "  [" << i << "] " << guiState.inputDevices[i].name << "\n";
            
            // Auto-select CABLE Output (VB-Audio Virtual Cable) as default input
            if (guiState.inputDevices[i].name.find("CABLE Output") != std::string::npos &&
                guiState.inputDevices[i].name.find("VB-Audio") != std::string::npos) {
                if (guiState.selectedInputDevice < 0) {  // Only if not already set
                    guiState.selectedInputDevice = static_cast<int>(i);
                    std::cout << "      ^ Auto-selected as default input\n";
                }
            }
        }
        std::cout << "Available Output Devices:\n";
        for (size_t i = 0; i < guiState.outputDevices.size(); ++i) {
            std::cout << "  [" << i << "] " << guiState.outputDevices[i].name << "\n";
        }
        std::cout << "\n";
        
        // If CABLE Output was found, switch to it immediately
        if (guiState.selectedInputDevice >= 0) {
            guiState.audioDeviceChanged = true;
        }
    }
    
    // Main loop (for display updates)
    while (m_running && !m_shouldStop) {
        // Check test duration
        if (m_settings.testDuration > 0) {
            auto elapsed = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - testStartTime).count();
            if (elapsed >= m_settings.testDuration) {
                std::cout << "\nTest duration reached (" << m_settings.testDuration << "s). Stopping.\n";
                break;
            }
        }
        
        // Update display (skip if headless)
        if (m_display) {
            if (m_display->shouldClose()) {
                m_shouldStop = true;
                break;
            }
            
            // Handle audio device changes from GUI
            GUIState& guiState = m_display->getGUIState();
            
            // Update atomic gain/bypass values from GUI (thread-safe for audio callback)
            m_inputGain.store(guiState.inputGain, std::memory_order_relaxed);
            m_outputGain.store(guiState.outputGain, std::memory_order_relaxed);
            m_bypassProcessing.store(guiState.bypassProcessing, std::memory_order_relaxed);
            
            // Update advanced processing options
            m_usePhaseVocoder = guiState.usePhaseVocoder;
            m_useMultiResolution = guiState.useMultiResolution;
            
            // Handle processing options change (reset state if needed)
            if (guiState.processingOptionsChanged) {
                guiState.processingOptionsChanged = false;
                std::cout << "\n=== Processing Options Changed ===\n";
                std::cout << "Phase Vocoder: " << (m_usePhaseVocoder ? "ON" : "OFF") << "\n";
                std::cout << "Multi-Resolution: " << (m_useMultiResolution ? "ON" : "OFF") << "\n";
                
                // Reset phase vocoders when toggling (clears phase history)
                if (m_phaseVocoderL) m_phaseVocoderL->reset();
                if (m_phaseVocoderR) m_phaseVocoderR->reset();
            }
            
            if (guiState.audioDeviceChanged) {
                guiState.audioDeviceChanged = false;
                
                // Stop current audio
                m_audioEngine->stop();
                
                // Get new device IDs
                int inputId = guiState.selectedInputDevice;
                int outputId = guiState.selectedOutputDevice;
                
                std::cout << "\n=== Changing Audio Devices ===\n";
                if (inputId >= 0 && inputId < static_cast<int>(guiState.inputDevices.size())) {
                    std::cout << "Input: " << guiState.inputDevices[inputId].name << "\n";
                } else {
                    std::cout << "Input: Default\n";
                }
                if (outputId >= 0 && outputId < static_cast<int>(guiState.outputDevices.size())) {
                    std::cout << "Output: " << guiState.outputDevices[outputId].name << "\n";
                } else {
                    std::cout << "Output: Default\n";
                }
                
                // Reinitialize audio engine with new devices
                m_audioEngine = std::make_unique<AudioEngine>();
                if (m_audioEngine->initialize(inputId, outputId, m_settings.sampleRate, 512)) {
                    m_audioEngine->setCallback([this](const float* input, float* output, int numFrames) {
                        audioCallback(input, output, numFrames);
                    });
                    m_audioEngine->start();
                    std::cout << "Audio engine restarted successfully\n";
                    
                    // Update sample rate in GUI and settings
                    int actualSampleRate = m_audioEngine->getSampleRate();
                    guiState.sampleRate = actualSampleRate;
                    
                    // Reinitialize spectral processor with new sample rate if changed
                    if (actualSampleRate != m_settings.sampleRate) {
                        std::cout << "Sample rate changed from " << m_settings.sampleRate 
                                  << " to " << actualSampleRate << " Hz - reinitializing SpectralProcessor\n";
                        m_settings.sampleRate = actualSampleRate;
                        
                        // Pause processing thread to prevent race condition
                        m_pauseProcessing.store(true, std::memory_order_release);
                        while (m_processingActive.load(std::memory_order_acquire)) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        }
                        
                        m_spectralProcessor = std::make_unique<SpectralProcessor>();
                        if (!m_spectralProcessor->initialize(m_settings.fftSize, m_settings.hopSize,
                                                              m_settings.sampleRate,
                                                              static_cast<WindowFunction>(m_settings.windowFunction))) {
                            std::cerr << "Failed to reinitialize spectral processor!\n";
                        } else {
                            std::cout << "SpectralProcessor reinitialized: FFT=" << m_settings.fftSize 
                                      << " Hop=" << m_settings.hopSize << " SR=" << m_settings.sampleRate << "\n";
                        }
                        
                        // Resume processing thread
                        m_pauseProcessing.store(false, std::memory_order_release);
                    }
                } else {
                    std::cerr << "Failed to restart audio engine with new devices!\n";
                }
            }
            
            // Handle processing parameter changes from GUI
            if (guiState.parametersChanged) {
                guiState.parametersChanged = false;
                
                int newFFTSize = guiState.getFFTSize();
                int newHopSize = guiState.getHopSize();
                int newImageSize = guiState.getImageSize();
                int newWindowFunc = guiState.windowFunction;
                int newBinsPerRow = guiState.getBinsPerRow();
                
                // Validate new parameters
                auto analysis = analyzeParameters(newFFTSize, newHopSize, newImageSize, newImageSize,
                                                  newBinsPerRow, m_settings.sampleRate);
                printParameterAnalysis(analysis, newFFTSize, newHopSize, newImageSize, newImageSize,
                                       newBinsPerRow, m_settings.sampleRate);
                
                // Auto-correct invalid parameters
                int correctedHeight = newImageSize;
                if (!analysis.valid) {
                    if (newImageSize < analysis.requiredHeight) {
                        correctedHeight = analysis.requiredHeight;
                        std::cout << "Auto-correcting imageHeight: " << newImageSize 
                                  << " -> " << correctedHeight << "\n";
                    }
                    // Check divisibility
                    if (newImageSize % newBinsPerRow != 0) {
                        // Round up to nearest multiple
                        int correctedWidth = ((newImageSize + newBinsPerRow - 1) / newBinsPerRow) * newBinsPerRow;
                        std::cout << "WARNING: imageWidth not divisible by binsPerRow. Consider " 
                                  << correctedWidth << " or change binsPerRow.\n";
                    }
                }
                
                // Update settings
                m_settings.fftSize = newFFTSize;
                m_settings.hopSize = newHopSize;
                m_settings.imageWidth = newImageSize;
                m_settings.imageHeight = std::max(correctedHeight, newImageSize);
                m_settings.windowFunction = newWindowFunc;
                
                // Pause processing thread to prevent race condition
                m_pauseProcessing.store(true, std::memory_order_release);
                while (m_processingActive.load(std::memory_order_acquire)) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
                
                // Reinitialize spectral processor with new parameters
                m_spectralProcessor = std::make_unique<SpectralProcessor>();
                if (!m_spectralProcessor->initialize(m_settings.fftSize, m_settings.hopSize,
                                                      m_settings.sampleRate,
                                                      static_cast<WindowFunction>(m_settings.windowFunction))) {
                    std::cerr << "Failed to reinitialize spectral processor!\n";
                } else {
                    std::cout << "SpectralProcessor reinitialized successfully\n";
                }
                
                // Resume processing thread
                m_pauseProcessing.store(false, std::memory_order_release);
                
                // Resize frame buffers for new image size
                // HSVEncoder uses static methods, so just resize the frames
                {
                    std::lock_guard<std::mutex> lock(m_frameMutex);
                    m_sendFrame.resize(m_settings.imageWidth, m_settings.imageHeight);
                    m_receiveFrame.resize(m_settings.imageWidth, m_settings.imageHeight);
                    std::cout << "Frame buffers resized to " << m_settings.imageWidth << "x" 
                              << m_settings.imageHeight << " (" << m_sendFrame.byteSize() << " bytes)\n";
                }
                
                // Print resource usage after change
                auto resources = getResourceUsage();
                std::cout << "Resources: GPU=" << formatBytes(resources.gpuMemUsed) 
                          << " | RAM=" << formatBytes(resources.processRam) << "\n";
                std::cout << "=== Parameters Applied ===\n\n";
            }
            
            // Sync encoding parameters from GUI (happens every frame, very cheap)
            {
                std::lock_guard<std::mutex> encLock(m_encodingMutex);
                m_encodingParams.binsPerRow = guiState.getBinsPerRow();
                m_encodingParams.minFreq = guiState.frequencyMin;
                m_encodingParams.maxFreq = guiState.frequencyMax;
                m_encodingParams.minDb = guiState.minDb;
                m_encodingParams.useLogFrequency = guiState.useLogFrequency;
                m_encodingParams.useLogYMapping = guiState.useLogYMapping;
                m_encodingParams.sampleRate = m_settings.sampleRate;
                m_encodingParams.fftSize = m_settings.fftSize;
                m_encodingParams.attackSmoothing = guiState.attackSmoothing;
                m_encodingParams.releaseSmoothing = guiState.releaseSmoothing;
                m_encodingParams.usePixelCountWeighting = guiState.usePixelCountWeighting;
                m_encodingParams.pixelCountExponent = guiState.pixelCountExponent;
                m_encodingParams.isExternalSource = guiState.isExternalSource;
            }
            
            // Sync limiter settings to SpectralProcessor
            if (guiState.limiterChanged) {
                guiState.limiterChanged = false;
                if (m_spectralProcessor) {
                    m_spectralProcessor->setLimiterMode(guiState.limiterMode);
                    m_spectralProcessor->setLimiterThreshold(guiState.limiterThreshold);
                }
            }
            
            // Handle Spout name changes
            if (guiState.spoutNamesChanged) {
                guiState.spoutNamesChanged = false;
                
                // Reinitialize Spout transport with new names
                if (m_spoutTransport) {
                    std::cout << "Reinitializing Spout with new names...\n";
                    std::cout << "  Sender: " << guiState.spoutSendName << "\n";
                    std::cout << "  Receiver: " << guiState.spoutReceiveName << "\n";
                    
                    m_spoutTransport->shutdown();
                    m_spoutTransport->initializeSender(guiState.spoutSendName, 
                                                       m_settings.imageWidth, m_settings.imageHeight);
                    m_spoutTransport->initializeReceiver(guiState.spoutReceiveName);
                    
                    std::cout << "Spout reinitialized successfully\n";
                }
            }
            
            // Handle diagnostic logging toggle
            if (guiState.loggingStateChanged) {
                guiState.loggingStateChanged = false;
                
                if (guiState.loggingEnabled && !m_diagnosticLogActive) {
                    // Start logging - create timestamped filename
                    auto now = std::chrono::system_clock::now();
                    auto time = std::chrono::system_clock::to_time_t(now);
                    char filename[256];
                    std::strftime(filename, sizeof(filename), "diagnostic_log_%Y%m%d_%H%M%S.csv", std::localtime(&time));
                    
                    m_diagnosticLog.open(filename);
                    if (m_diagnosticLog.is_open()) {
                        // Write settings header (for reproducibility)
                        m_diagnosticLog << "# AVA 10.0 Diagnostic Log\n";
                        m_diagnosticLog << "# Settings at start:\n";
                        m_diagnosticLog << "#   FFT Size: " << m_settings.fftSize << "\n";
                        m_diagnosticLog << "#   Hop Size: " << m_settings.hopSize << "\n";
                        m_diagnosticLog << "#   Sample Rate: " << m_settings.sampleRate << "\n";
                        m_diagnosticLog << "#   Image Size: " << m_settings.imageWidth << "x" << m_settings.imageHeight << "\n";
                        m_diagnosticLog << "#   Bins Per Row: " << m_encodingParams.binsPerRow << "\n";
                        m_diagnosticLog << "#   Freq Range: " << m_encodingParams.minFreq << " - " << m_encodingParams.maxFreq << " Hz\n";
                        m_diagnosticLog << "#   dB Range: " << m_encodingParams.minDb << " - " << m_encodingParams.maxDb << " dB\n";
                        m_diagnosticLog << "#   Log Frequency: " << (m_encodingParams.useLogFrequency ? "true" : "false") << "\n";
                        m_diagnosticLog << "#   Log Y Mapping: " << (m_encodingParams.useLogYMapping ? "true" : "false") << "\n";
                        m_diagnosticLog << "#   Attack Smoothing: " << m_encodingParams.attackSmoothing << "\n";
                        m_diagnosticLog << "#   Release Smoothing: " << m_encodingParams.releaseSmoothing << "\n";
                        m_diagnosticLog << "#   Input Gain: " << m_inputGain.load() << "\n";
                        m_diagnosticLog << "#   Output Gain: " << m_outputGain.load() << "\n";
                        m_diagnosticLog << "#   Bypass Processing: " << (m_bypassProcessing.load() ? "true" : "false") << "\n";
                        m_diagnosticLog << "#   Bypass All: " << (m_settings.bypassAll ? "true" : "false") << "\n";
                        m_diagnosticLog << "#   Bypass Spout: " << (m_settings.bypassSpout ? "true" : "false") << "\n";
                        m_diagnosticLog << "#\n";
                        
                        // Write data header
                        m_diagnosticLog << "timestamp_ms,input_peak_l,input_peak_r,input_db,input_clipped,"
                                        << "output_peak_l,output_peak_r,output_db,output_clipped,"
                                        << "dominant_freq_hz,dominant_hue,max_saturation,"
                                        << "fft_time_ms,encode_time_ms,transport_time_ms,multires_time_ms,multires_enabled,"
                                        << "frames_sent,frames_recv,"
                                        << "sent_hue,sent_sat,recv_hue,recv_sat,"
                                        << "output_freq_hz,output_hue,audio_buffer_used,"
                                        << "diag_peak_before_fft,diag_raw_mag_max,diag_norm_mag_max,diag_max_sat\n";
                        m_diagnosticLog.flush();
                        m_diagnosticLogActive = true;
                        guiState.currentLogFile = filename;
                        std::cout << "Diagnostic logging started: " << filename << "\n";
                    } else {
                        std::cerr << "Failed to open diagnostic log file: " << filename << "\n";
                        guiState.loggingEnabled = false;
                    }
                } else if (!guiState.loggingEnabled && m_diagnosticLogActive) {
                    // Stop logging
                    m_diagnosticLog.close();
                    m_diagnosticLogActive = false;
                    std::cout << "Diagnostic logging stopped: " << guiState.currentLogFile << "\n";
                    guiState.currentLogFile.clear();
                }
            }
            
            // Write diagnostic log entry (with crash-safe flush)
            if (m_diagnosticLogActive && m_diagnosticLog.is_open()) {
                auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - testStartTime).count();
                
                m_diagnosticLog << elapsedMs << ","
                               << guiState.inputLevelL << ","
                               << guiState.inputLevelR << ","
                               << guiState.inputPeakDb << ","
                               << (guiState.inputClipped ? 1 : 0) << ","
                               << guiState.outputLevelL << ","
                               << guiState.outputLevelR << ","
                               << guiState.outputPeakDb << ","
                               << (guiState.outputClipped ? 1 : 0) << ","
                               << guiState.inputDominantFreq << ","
                               << guiState.inputDominantHue << ","
                               << guiState.diagMaxSaturation << ","
                               << guiState.fftTimeMs << ","
                               << guiState.encodeTimeMs << ","
                               << guiState.transportTimeMs << ","
                               << guiState.multiResTimeMs << ","
                               << (guiState.multiResEnabled ? 1 : 0) << ","
                               << guiState.framesSent << ","
                               << guiState.framesReceived << ","
                               << guiState.sentDominantHue << ","
                               << guiState.sentDominantSaturation << ","
                               << guiState.receivedDominantHue << ","
                               << guiState.receivedDominantSaturation << ","
                               << guiState.outputDominantFreq << ","
                               << guiState.outputDominantHue << ","
                               << guiState.audioBufferUsed << ","
                               << guiState.diagInputPeakBeforeFFT << ","
                               << guiState.diagRawMagnitudeMax << ","
                               << guiState.diagNormalizedMagnitudeMax << ","
                               << guiState.diagMaxSaturation << "\n";
                m_diagnosticLog.flush();  // Crash-safe: immediate flush
            }
            
            // Update input levels from audio engine
            m_display->updateInputLevels(m_audioEngine->getInputPeak(), m_audioEngine->getInputPeak());
            
            // Push diagnostic values from processing thread to GUI state
            guiState.diagInputPeakBeforeFFT = m_diagInputPeakBeforeFFT.load(std::memory_order_relaxed);
            guiState.diagRawMagnitudeMax = m_diagRawMagnitudeMax.load(std::memory_order_relaxed);
            guiState.diagNormalizedMagnitudeMax = m_diagNormalizedMagnitudeMax.load(std::memory_order_relaxed);
            guiState.diagMaxSaturation = m_diagMaxSaturation.load(std::memory_order_relaxed);
            guiState.inputDominantFreq = m_diagDominantFreq.load(std::memory_order_relaxed);
            guiState.inputDominantHue = m_diagDominantHue.load(std::memory_order_relaxed);
            guiState.outputLevelL = m_diagOutputPeakL.load(std::memory_order_relaxed);
            guiState.outputLevelR = m_diagOutputPeakR.load(std::memory_order_relaxed);
            guiState.inputClipped = m_diagInputClipped.load(std::memory_order_relaxed);
            guiState.outputClipped = m_diagOutputClipped.load(std::memory_order_relaxed);
            // Calculate dB values
            guiState.inputPeakDb = (guiState.inputLevelL > 0.0001f) ? 20.0f * std::log10(guiState.inputLevelL) : -120.0f;
            guiState.outputPeakDb = (guiState.outputLevelL > 0.0001f) ? 20.0f * std::log10(guiState.outputLevelL) : -120.0f;
            
            // Wire additional diagnostic values from processing thread
            guiState.encodeTimeMs = m_diagEncodeTimeMs.load(std::memory_order_relaxed);
            guiState.transportTimeMs = m_diagTransportTimeMs.load(std::memory_order_relaxed);
            guiState.multiResTimeMs = m_diagMultiResTimeMs.load(std::memory_order_relaxed);
            guiState.multiResEnabled = m_diagMultiResEnabled.load(std::memory_order_relaxed);
            guiState.sentDominantHue = m_diagSentDominantHue.load(std::memory_order_relaxed);
            guiState.sentDominantSaturation = m_diagSentDominantSaturation.load(std::memory_order_relaxed);
            guiState.receivedDominantHue = m_diagReceivedDominantHue.load(std::memory_order_relaxed);
            guiState.receivedDominantSaturation = m_diagReceivedDominantSaturation.load(std::memory_order_relaxed);
            guiState.outputDominantFreq = m_diagOutputDominantFreq.load(std::memory_order_relaxed);
            guiState.outputDominantHue = m_diagOutputDominantHue.load(std::memory_order_relaxed);
            guiState.audioBufferUsed = m_diagAudioBufferUsed.load(std::memory_order_relaxed);
            
            // Wire TD clipping prevention headroom
            guiState.headroomWarning = m_diagHeadroomWarning.load(std::memory_order_relaxed);
            guiState.headroomAlert = m_diagHeadroomAlert.load(std::memory_order_relaxed);
            
            // Rolling 2-second averages (EMA with alpha ≈ 0.01 at ~47fps)
            // Using EMA: new_avg = alpha * current + (1 - alpha) * old_avg
            const float alpha = 0.01f;  // ~2 second window at 47fps
            guiState.rolling.inputPeakL = alpha * guiState.inputLevelL + (1.0f - alpha) * guiState.rolling.inputPeakL;
            guiState.rolling.inputPeakR = alpha * guiState.inputLevelR + (1.0f - alpha) * guiState.rolling.inputPeakR;
            guiState.rolling.outputPeakL = alpha * guiState.outputLevelL + (1.0f - alpha) * guiState.rolling.outputPeakL;
            guiState.rolling.outputPeakR = alpha * guiState.outputLevelR + (1.0f - alpha) * guiState.rolling.outputPeakR;
            guiState.rolling.dominantFreq = alpha * guiState.inputDominantFreq + (1.0f - alpha) * guiState.rolling.dominantFreq;
            guiState.rolling.fftTimeMs = alpha * guiState.fftTimeMs + (1.0f - alpha) * guiState.rolling.fftTimeMs;
            guiState.rolling.encodeTimeMs = alpha * guiState.encodeTimeMs + (1.0f - alpha) * guiState.rolling.encodeTimeMs;
            guiState.rolling.transportTimeMs = alpha * guiState.transportTimeMs + (1.0f - alpha) * guiState.rolling.transportTimeMs;
            guiState.rolling.sentHue = alpha * guiState.sentDominantHue + (1.0f - alpha) * guiState.rolling.sentHue;
            guiState.rolling.sentSat = alpha * guiState.sentDominantSaturation + (1.0f - alpha) * guiState.rolling.sentSat;
            guiState.rolling.recvHue = alpha * guiState.receivedDominantHue + (1.0f - alpha) * guiState.rolling.recvHue;
            guiState.rolling.recvSat = alpha * guiState.receivedDominantSaturation + (1.0f - alpha) * guiState.rolling.recvSat;
            
            // Compute SNR and input/output delta for rolling average
            float avgInputPeak = (guiState.rolling.inputPeakL + guiState.rolling.inputPeakR) / 2.0f;
            float avgOutputPeak = (guiState.rolling.outputPeakL + guiState.rolling.outputPeakR) / 2.0f;
            float deltaPeak = std::abs(avgInputPeak - avgOutputPeak);
            guiState.rolling.inputOutputDelta = alpha * deltaPeak + (1.0f - alpha) * guiState.rolling.inputOutputDelta;
            // Simple SNR estimate: 20 * log10(signal / noise)
            if (deltaPeak > 0.0001f && avgInputPeak > 0.0001f) {
                float snr = 20.0f * std::log10(avgInputPeak / deltaPeak);
                guiState.rolling.snrDb = alpha * snr + (1.0f - alpha) * guiState.rolling.snrDb;
            }
            
            // Burst Metric Collection - log to file every N frames
            if (guiState.burstMetricsEnabled && m_diagnosticLogActive && m_diagnosticLog.is_open()) {
                static int burstIntervalCounter = 0;
                
                if (++burstIntervalCounter >= guiState.burstInterval) {
                    burstIntervalCounter = 0;
                    guiState.burstCount++;
                    
                    // Log burst entry with 5 sequential frames of data
                    auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - testStartTime).count();
                    
                    m_diagnosticLog << "# BURST " << guiState.burstCount << " at " << elapsedMs << "ms\n";
                    m_diagnosticLog << "# Rolling 2s Avg: InputL=" << guiState.rolling.inputPeakL 
                                   << " OutputL=" << guiState.rolling.outputPeakL
                                   << " Delta=" << guiState.rolling.inputOutputDelta
                                   << " SNR=" << guiState.rolling.snrDb << "dB\n";
                    m_diagnosticLog << "# Hue: Sent=" << guiState.rolling.sentHue 
                                   << " Recv=" << guiState.rolling.recvHue
                                   << " Sat: Sent=" << guiState.rolling.sentSat
                                   << " Recv=" << guiState.rolling.recvSat << "\n";
                    m_diagnosticLog << "# Timing: FFT=" << guiState.rolling.fftTimeMs 
                                   << "ms Encode=" << guiState.rolling.encodeTimeMs
                                   << "ms Transport=" << guiState.rolling.transportTimeMs << "ms\n";
                    m_diagnosticLog.flush();
                }
            }
            
            // Update GUI status
            m_display->updateStatus(
                m_audioEngine->getCpuLoad(),
                m_metrics.fftTimeMs,
                m_transportStatus.framesSent,
                m_transportStatus.framesReceived
            );
            
            // Update Spout connection status in GUI (reuse guiState from above)
            guiState.spoutSenderActive = m_transportStatus.spoutSendConnected;
            guiState.spoutReceiverActive = m_transportStatus.spoutReceiveConnected;
            
            // Update textures
            {
                std::lock_guard<std::mutex> lock(m_frameMutex);
                if (m_newSendFrame) {
                    m_display->updateSendFrame(m_sendFrame);
                    m_newSendFrame = false;
                }
                if (m_newReceiveFrame) {
                    m_display->updateReceiveFrame(m_receiveFrame);
                    m_newReceiveFrame = false;
                }
            }
            
            m_display->render();
            m_display->pollEvents();
        }
        
        // Print status periodically
        static int frameCounter = 0;
        static auto lastResourceCheck = std::chrono::steady_clock::now();
        static auto lastQualityCheck = std::chrono::steady_clock::now();
        
        if (++frameCounter % 100 == 0) {
            float inputPeak = m_audioEngine->getInputPeak();
            
            // Get resource usage every ~5 seconds (expensive call)
            static std::string gpuStr = "?", ramStr = "?";
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::seconds>(now - lastResourceCheck).count() >= 5) {
                auto resources = getResourceUsage();
                gpuStr = formatBytes(resources.gpuMemUsed);
                ramStr = formatBytes(resources.processRam);
                lastResourceCheck = now;
            }
            
            // Calculate audio quality metrics every 2 seconds
            if (std::chrono::duration_cast<std::chrono::seconds>(now - lastQualityCheck).count() >= 2) {
                // Find optimal lag using cross-correlation peak detection
                // Search range: 0 to fftSize*2 samples
                int maxSearchLag = std::min(m_settings.fftSize * 3, static_cast<int>(HISTORY_SIZE / 4));
                int windowSize = static_cast<int>(HISTORY_SIZE / 2);  // Compare half the buffer
                
                // Compute mean values first
                double inputMean = 0, outputMean = 0;
                for (int i = 0; i < windowSize; ++i) {
                    size_t idx = (m_historyWritePos + HISTORY_SIZE - windowSize + i) % HISTORY_SIZE;
                    inputMean += m_inputHistory[idx];
                    outputMean += m_outputHistory[idx];
                }
                inputMean /= windowSize;
                outputMean /= windowSize;
                
                // Find best lag by searching for correlation peak
                int bestLag = 0;
                double bestCorr = -1.0;
                
                // Coarse search every 64 samples
                for (int lag = 0; lag < maxSearchLag; lag += 64) {
                    double cross = 0, inVar = 0, outVar = 0;
                    int compareLen = windowSize - lag;
                    
                    for (int i = 0; i < compareLen; ++i) {
                        size_t inIdx = (m_historyWritePos + HISTORY_SIZE - windowSize + i) % HISTORY_SIZE;
                        size_t outIdx = (m_historyWritePos + HISTORY_SIZE - windowSize + i + lag) % HISTORY_SIZE;
                        
                        double inVal = m_inputHistory[inIdx] - inputMean;
                        double outVal = m_outputHistory[outIdx] - outputMean;
                        
                        cross += inVal * outVal;
                        inVar += inVal * inVal;
                        outVar += outVal * outVal;
                    }
                    
                    double corr = (inVar > 1e-10 && outVar > 1e-10) ? cross / std::sqrt(inVar * outVar) : 0;
                    if (corr > bestCorr) {
                        bestCorr = corr;
                        bestLag = lag;
                    }
                }
                
                // Fine search around best lag (+/- 64 samples)
                int fineStart = std::max(0, bestLag - 64);
                int fineEnd = std::min(maxSearchLag, bestLag + 64);
                for (int lag = fineStart; lag < fineEnd; ++lag) {
                    double cross = 0, inVar = 0, outVar = 0;
                    int compareLen = windowSize - lag;
                    
                    for (int i = 0; i < compareLen; ++i) {
                        size_t inIdx = (m_historyWritePos + HISTORY_SIZE - windowSize + i) % HISTORY_SIZE;
                        size_t outIdx = (m_historyWritePos + HISTORY_SIZE - windowSize + i + lag) % HISTORY_SIZE;
                        
                        double inVal = m_inputHistory[inIdx] - inputMean;
                        double outVal = m_outputHistory[outIdx] - outputMean;
                        
                        cross += inVal * outVal;
                        inVar += inVal * inVal;
                        outVar += outVal * outVal;
                    }
                    
                    double corr = (inVar > 1e-10 && outVar > 1e-10) ? cross / std::sqrt(inVar * outVar) : 0;
                    if (corr > bestCorr) {
                        bestCorr = corr;
                        bestLag = lag;
                    }
                }
                
                // Now compute quality metrics at the optimal lag
                double inputSqSum = 0, errorSum = 0;
                float maxError = 0;
                int compareLen = windowSize - bestLag;
                
                for (int i = 0; i < compareLen; ++i) {
                    size_t inIdx = (m_historyWritePos + HISTORY_SIZE - windowSize + i) % HISTORY_SIZE;
                    size_t outIdx = (m_historyWritePos + HISTORY_SIZE - windowSize + i + bestLag) % HISTORY_SIZE;
                    
                    float in = m_inputHistory[inIdx];
                    float out = m_outputHistory[outIdx];
                    float err = in - out;
                    
                    inputSqSum += in * in;
                    errorSum += err * err;
                    maxError = std::max(maxError, std::abs(err));
                }
                
                m_qualityMetrics.inputRms = std::sqrt(static_cast<float>(inputSqSum / compareLen));
                m_qualityMetrics.rmsError = std::sqrt(static_cast<float>(errorSum / compareLen));
                m_qualityMetrics.peakError = maxError;
                m_qualityMetrics.correlation = static_cast<float>(bestCorr);
                m_qualityMetrics.samplesCompared = compareLen;
                
                // Calculate SNR
                if (m_qualityMetrics.rmsError > 1e-10f && inputSqSum > 1e-10) {
                    m_qualityMetrics.snrDb = 10.0f * std::log10(static_cast<float>(inputSqSum / errorSum));
                } else if (inputSqSum > 1e-10) {
                    m_qualityMetrics.snrDb = 100.0f;  // Essentially perfect
                } else {
                    m_qualityMetrics.snrDb = 0.0f;  // No signal
                }
                
                // Store detected latency
                m_qualityMetrics.detectedLatencySamples = bestLag;
                m_qualityMetrics.detectedLatencyMs = static_cast<float>(bestLag) * 1000.0f / m_settings.sampleRate;
                lastQualityCheck = now;
            }
            
            // Print status with quality metrics
            std::cout << "\rFrames: " << m_transportStatus.framesSent 
                      << "/" << m_transportStatus.framesReceived
                      << " | Peak: " << std::fixed << std::setprecision(3) << inputPeak
                      << " | FFT: " << std::setprecision(2) << m_metrics.fftTimeMs << "ms"
                      << " | SNR: " << std::setprecision(1) << m_qualityMetrics.snrDb << "dB"
                      << " | Corr: " << std::setprecision(3) << m_qualityMetrics.correlation
                      << " | Lat: " << std::setprecision(1) << m_qualityMetrics.detectedLatencyMs << "ms"
                      << "   " << std::flush;
            
            // CSV logging
            if (csvLog.is_open()) {
                auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - testStartTime).count();
                csvLog << elapsedMs << ","
                       << m_transportStatus.framesSent << ","
                       << m_transportStatus.framesReceived << ","
                       << inputPeak << ","
                       << m_metrics.fftTimeMs << ","
                       << m_qualityMetrics.snrDb << ","
                       << m_qualityMetrics.correlation << ","
                       << m_qualityMetrics.detectedLatencyMs << ","
                       << m_outputUnderruns.load() << ","
                       << m_inputOverruns.load() << ","
                       << m_minRingAvail.load() << ","
                       << m_maxRingAvail.load() << "\n";
            }
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(16));  // ~60fps
    }
    
    // Close CSV log
    if (csvLog.is_open()) {
        csvLog.close();
        std::cout << "\nLog saved to: " << m_settings.logFile << "\n";
    }
    
    // JSON output if requested
    if (m_settings.jsonOutput) {
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - testStartTime).count();
        
        std::cout << "\n{\n";
        std::cout << "  \"duration_ms\": " << elapsedMs << ",\n";
        std::cout << "  \"frames_sent\": " << m_transportStatus.framesSent << ",\n";
        std::cout << "  \"frames_received\": " << m_transportStatus.framesReceived << ",\n";
        std::cout << "  \"underruns\": " << m_outputUnderruns.load() << ",\n";
        std::cout << "  \"overruns\": " << m_inputOverruns.load() << ",\n";
        std::cout << "  \"snr_db\": " << m_qualityMetrics.snrDb << ",\n";
        std::cout << "  \"correlation\": " << m_qualityMetrics.correlation << ",\n";
        std::cout << "  \"latency_ms\": " << m_qualityMetrics.detectedLatencyMs << ",\n";
        std::cout << "  \"fft_time_ms\": " << m_metrics.fftTimeMs << ",\n";
        std::cout << "  \"fft_size\": " << m_settings.fftSize << ",\n";
        std::cout << "  \"hop_size\": " << m_settings.hopSize << ",\n";
        std::cout << "  \"sample_rate\": " << m_settings.sampleRate << ",\n";
        std::cout << "  \"bypass_mode\": \"" << (m_settings.bypassAll ? "internal" : 
                                                 (m_settings.bypassSpout ? "spout" : "normal")) << "\"\n";
        std::cout << "}\n";
    }
    
    stop();
}

void Application::stop() {
    m_shouldStop = true;
    m_running = false;
    
    // Close diagnostic log if active
    if (m_diagnosticLogActive && m_diagnosticLog.is_open()) {
        m_diagnosticLog.close();
        m_diagnosticLogActive = false;
        std::cout << "Diagnostic logging stopped.\n";
    }
    
    if (m_processThread.joinable()) {
        m_processThread.join();
    }
    
    if (m_audioEngine) {
        m_audioEngine->stop();
    }
    
    std::cout << "\nStopped.\n";
}

} // namespace avrt
