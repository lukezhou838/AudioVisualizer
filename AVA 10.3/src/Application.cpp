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
                              const std::string& sendName, const std::string& receiveName,
                              const std::string& shmemSendName, const std::string& shmemReceiveName) {
    m_settings = settings;
    m_shmemRecvName = shmemReceiveName;  // Store for transport thread
    m_usePhaseVocoder = settings.usePhaseVocoder;       // Set from CLI/config
    m_useMultiResolution = settings.useMultiResolution; // Set from CLI/config
    m_encodingParams.binsPerRow = settings.initialBinsPerRow;  // Set from CLI/config
    m_encodingParams.sampleRate = settings.sampleRate;
    m_encodingParams.fftSize = settings.getEffectiveFftSize();
    m_startTime = std::chrono::steady_clock::now();  // Record app start time for diagnostics

    const int effectiveFftSize = m_settings.getEffectiveFftSize();
    const int effectiveHopSize = m_settings.getEffectiveHopSize();
    
    std::cout << "\n=== AVA 10.3 ===\n";
    std::cout << "FFT Size: " << effectiveFftSize << "\n";
    std::cout << "Hop Size: " << effectiveHopSize << "\n";
    std::cout << "Image Size: " << settings.imageWidth << "x" << settings.imageHeight << "\n";
    std::cout << "Frame Rate: " << m_settings.getFrameRate() << " fps\n";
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
    
    // Initialize audio engine — ASIO only, 5ms (240-sample) buffer
    m_audioEngine = std::make_unique<AudioEngine>();

    // Resolve device names from WASAPI device list so ASIO channel
    // auto-detection can find the correct channels by name substring match.
    // When the user hasn't specified explicit device IDs, default to:
    //   Input  → "CABLE Output" (VB-Audio Virtual Cable, carries TD/DAW audio)
    //   Output → "Headphones"   (Senary Audio, the headphone jack)
    {
        auto inDevices  = m_audioEngine->getInputDevices();
        auto outDevices = m_audioEngine->getOutputDevices();
        std::string inName, outName;

        auto nameContains = [](const std::string& s, const std::string& sub) {
            std::string sl = s, subl = sub;
            std::transform(sl.begin(), sl.end(), sl.begin(), ::tolower);
            std::transform(subl.begin(), subl.end(), subl.begin(), ::tolower);
            return sl.find(subl) != std::string::npos;
        };

        if (inputDeviceId >= 0 && inputDeviceId < static_cast<int>(inDevices.size())) {
            inName = inDevices[inputDeviceId].name;
        } else if (!inDevices.empty()) {
            // Prefer VB-Audio "CABLE Output" — that's the virtual cable
            // that receives audio from TouchDesigner / DAW.
            for (auto& d : inDevices)
                if (nameContains(d.name, "CABLE Output")) { inName = d.name; break; }
            if (inName.empty()) inName = inDevices[0].name;
        }

        if (outputDeviceId >= 0 && outputDeviceId < static_cast<int>(outDevices.size())) {
            outName = outDevices[outputDeviceId].name;
        } else if (!outDevices.empty()) {
            // Prefer "Hi-Fi Cable Input" for the test harness recording chain.
            for (auto& d : outDevices)
                if (nameContains(d.name, "Hi-Fi Cable Input")) { outName = d.name; break; }
            if (outName.empty())
                for (auto& d : outDevices) if (d.isDefault) { outName = d.name; break; }
            if (outName.empty()) outName = outDevices[0].name;
        }

        std::cerr << "[Audio] Preferred input device:  " << inName  << "\n";
        std::cerr << "[Audio] Preferred output device: " << outName << "\n";
        m_audioEngine->setPreferredDeviceNames(inName, outName);
    }

    AudioEngine::Backend preferredBackend =
        (m_settings.audioBackend == AudioBackend::ASIO) ? AudioEngine::Backend::ASIO : AudioEngine::Backend::WASAPI;
    if (!m_audioEngine->initialize(inputDeviceId, outputDeviceId,
                                   settings.sampleRate, 512,
                                   preferredBackend)) {
        const std::string& lastError = m_audioEngine->getLastAsioError();
        if (!lastError.empty()) {
            std::cerr << "Failed to initialize audio engine: " << lastError << std::endl;
        } else {
            std::cerr << "Failed to initialize audio engine" << std::endl;
        }
        return false;
    }
    
    // Use the ACTUAL sample rate from the audio device (may differ from requested)
    int actualSampleRate = m_audioEngine->getSampleRate();
    if (actualSampleRate != settings.sampleRate) {
        std::cout << "Note: Using device sample rate " << actualSampleRate 
                  << " Hz (requested " << settings.sampleRate << " Hz)\n";
        m_settings.sampleRate = actualSampleRate;
    }
    // Initialise AudioFilePlayer with the real device SR so that any file loaded
    // later uses the correct resampling ratio from the start.
    m_audioFilePlayer.setTargetSampleRate(actualSampleRate);

    // Pre-allocate passthrough audio buffers on the main thread.
    // The audio callback must NEVER heap-allocate — risk of priority inversion
    // with the Windows heap lock on the TIME_CRITICAL WASAPI audio thread.
    {
        int bufSize = m_audioEngine->getBufferSize();
        m_ptBufL.resize(bufSize, 0.0f);
        m_ptBufR.resize(bufSize, 0.0f);
    }

    // Set signal passthrough from settings (works with both test signals and audio files)
    m_signalPassthrough = settings.signalPassthrough;

    // If --signal-passthrough was specified but no audio file and no test signal,
    // default to test signal mode so there's something to pass through.
    bool needTestSignal = settings.useTestSignal ||
        (settings.signalPassthrough && !settings.useAudioFile);

    // If --audio-file was specified on the command line, load it now.
    // The resampling ratio in the player is already correct at this point.
    if (settings.useAudioFile && !settings.audioFilePath.empty()) {
        m_useAudioFile = true;
        m_audioFilePlayer.setLoop(settings.audioFileLoop);
        if (!m_audioFilePlayer.load(settings.audioFilePath)) {
            std::cerr << "[AudioFilePlayer] Failed to load '" << settings.audioFilePath << "'\n";
            m_useAudioFile = false;
        } else {
            std::cout << "[AudioFilePlayer] CLI file loaded: " << settings.audioFilePath
                      << " | target SR=" << actualSampleRate
                      << " | file SR=" << m_audioFilePlayer.getSampleRate()
                      << " | step=" << (actualSampleRate != m_audioFilePlayer.getSampleRate()
                            ? std::to_string(static_cast<double>(m_audioFilePlayer.getSampleRate()) / actualSampleRate)
                            : "1.0 (no resampling)")
                      << "\n";
        }
    }

    // Use default binsPerRow=8 for analysis
    auto analysis = analyzeParameters(effectiveFftSize, effectiveHopSize,
                                       settings.imageWidth, settings.imageHeight,
                                       8, m_settings.sampleRate);
    printParameterAnalysis(analysis, effectiveFftSize, effectiveHopSize,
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
    if (!m_spectralProcessor->initialize(effectiveFftSize, effectiveHopSize,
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
    if (!m_phaseVocoderL->initialize(effectiveFftSize, effectiveHopSize, m_settings.sampleRate) ||
        !m_phaseVocoderR->initialize(effectiveFftSize, effectiveHopSize, m_settings.sampleRate)) {
        std::cerr << "Failed to initialize phase vocoder" << std::endl;
        return false;
    }
    m_phaseVocoderL->setHybridBlendFactor(m_settings.hybridBlendFactor);
    m_phaseVocoderR->setHybridBlendFactor(m_settings.hybridBlendFactor);
    // Adaptive blend: optimal when multi-res FFT assigns different sizes per band
    bool initAdaptive = m_useMultiResolution && m_usePhaseVocoder;
    m_phaseVocoderL->setAdaptiveBlend(initAdaptive);
    m_phaseVocoderR->setAdaptiveBlend(initAdaptive);
    std::cout << "Phase vocoder initialized" << (m_usePhaseVocoder ? " (ACTIVE)" : " (standby)") << std::endl;

    // Initialize GPU acceleration for phase vocoder (required)
    if (!m_phaseVocoderL->initializeGPU() || !m_phaseVocoderR->initializeGPU()) {
        std::cerr << "Phase vocoder: GPU initialization failed — cannot continue\n";
        return false;
    }
    std::cout << "Phase vocoder: GPU mode ACTIVE (analysis parallel, synthesis on-device)\n";
    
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
    // Use shmemSendName (sendName + ".shmem") to avoid colliding with the
    // Spout named section which uses the plain sendName.
    if (settings.transportMode == 0 || settings.transportMode == 2) {
        m_sharedMemSender = std::make_unique<SharedMemoryTransport>();
        if (!m_sharedMemSender->initializeSender(shmemSendName, settings.imageWidth, settings.imageHeight)) {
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
        if (!m_display->initialize(settings.imageWidth, settings.imageHeight, "AVA 10.3")) {
            std::cerr << "Failed to initialize display (non-fatal)" << std::endl;
            m_display.reset();
        } else {
            m_display->setShowSendDisplay(settings.showSendDisplay);
            m_display->setShowReceiveDisplay(settings.showReceiveDisplay);
            m_display->setUsePhaseVocoder(settings.usePhaseVocoder);  // Initialize from CLI settings

            GUIState& gui = m_display->getGUIState();
            gui.lowLatencyMode = m_settings.lowLatencyMode;
            gui.hybridBlendFactor = m_settings.hybridBlendFactor;
            gui.tdFpsTarget = m_settings.tdFpsTarget;
            gui.interpolateSpectralFrames = m_settings.interpolateSpectralFrames;
            gui.audioBackendIndex = (m_settings.audioBackend == AudioBackend::ASIO) ? 0 : 1;
            gui.sampleRate = m_settings.sampleRate;
            gui.audioBufferSize = m_audioEngine->getBufferSize();
            gui.loggingEnabled = true;
            gui.loggingStateChanged = true;
            
            // Sync audio file state from CLI so the GUI loop doesn't override it
            if (m_useAudioFile) {
                gui.useAudioFile = true;
                gui.audioFileLoop = settings.audioFileLoop;
                gui.audioFilePlaying = true;  // auto-play when loaded via CLI
                strncpy(gui.audioFilePath, settings.audioFilePath.c_str(), sizeof(gui.audioFilePath) - 1);
                gui.audioFilePath[sizeof(gui.audioFilePath) - 1] = '\0';
            }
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
    
    // Initialize INPUT audio recording if requested (for live testing comparison)
    if (!settings.recordInputFile.empty()) {
        m_inputWavWriter = std::make_unique<WavWriter>();
        if (!m_inputWavWriter->open(settings.recordInputFile, m_settings.sampleRate, 2)) {
            std::cerr << "Warning: Failed to open input WAV recording file: " << settings.recordInputFile << std::endl;
            m_inputWavWriter.reset();
        }
    }
    
    // Initialize test signal generator if test signal mode is enabled
    if (needTestSignal) {
        m_useTestSignal = true;
        m_testSignalGen = std::make_unique<TestSignalGenerator>(m_settings.sampleRate);
        
        // Generate test signal for duration of test + 5 seconds buffer
        float signalDuration = std::max(30.0f, settings.testDuration + 5.0f);
        m_testSignalData = m_testSignalGen->generate(settings.testSignalType, 
                                                      signalDuration, 
                                                      settings.testSignalAmplitude);
        m_testSignalReadPos = 0;
        
        // Sync GuiState so the runtime toggle handler doesn't see a mismatch
        // and immediately undo the CLI-initiated test signal.
        if (m_display) {
            GUIState& gui = m_display->getGUIState();
            gui.useTestSignal       = true;
            gui.testSignalTypeIdx   = static_cast<int>(settings.testSignalType);
            gui.testSignalAmplitude = settings.testSignalAmplitude;
        }
        
        std::string signalName;
        switch (settings.testSignalType) {
            case TestSignalType::Silence: signalName = "Silence"; break;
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
            m_spectralLog << "# FFT Size: " << effectiveFftSize << "\n";
            m_spectralLog << "# Hop Size: " << effectiveHopSize << "\n";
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
            m_sampleLog << "# FFT Size: " << effectiveFftSize << "\n";
            m_sampleLog << "# Hop Size: " << effectiveHopSize << "\n";
            m_sampleLog << "# Phase Vocoder: " << (settings.usePhaseVocoder ? "ON" : "OFF") << "\n";
            m_sampleLog << "# Test Signal: " << (settings.useTestSignal ? "YES" : "NO") << "\n";
            m_sampleLog << "#\n";
            m_sampleLog << "# Format: sample_num,input_L,input_R,output_L,output_R\n";
            std::cout << "Sample-level logging to: " << settings.sampleLogFile << "\n";
        } else {
            std::cerr << "Warning: Failed to open sample log file: " << settings.sampleLogFile << "\n";
        }
    }
    
    // Initialize SpectralProcessor limiter state
    if (m_spectralProcessor) {
        int initialLimiterMode = (m_settings.bypassAll || m_settings.codecTest) ? 0 : 1; // 0=None, 1=SoftClip
        if (m_display) {
            initialLimiterMode = (m_settings.bypassAll || m_settings.codecTest) ? 0 : m_display->getGUIState().limiterMode;
        }
        m_spectralProcessor->setLimiterMode(initialLimiterMode);
    }

    // Set audio callback
    m_audioEngine->setCallback([this](const float* input, float* output, int numFrames) {
        audioCallback(input, output, numFrames);
    });
    
    return true;
}

void Application::audioCallback(const float* input, float* output, int numFrames) {
    auto cbStart = std::chrono::steady_clock::now();
    m_totalCallbacks++;

    // Capture audio callback thread ID on first invocation
    if (m_audioCallbackThreadId.load(std::memory_order_relaxed) == 0) {
        m_audioCallbackThreadId.store(
            static_cast<uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id())),
            std::memory_order_relaxed);
    }

    // Get atomic gain/bypass values (thread-safe)
    float inGain = (m_signalPassthrough || m_settings.bypassAll || m_settings.codecTest) ? 1.0f : m_inputGain.load(std::memory_order_relaxed);
    float outGain = (m_signalPassthrough || m_settings.bypassAll || m_settings.codecTest) ? 1.0f : m_outputGain.load(std::memory_order_relaxed);
    bool bypass = m_bypassProcessing.load(std::memory_order_relaxed);
    
    // BYPASS MODE: Direct pass-through without processing
    if (bypass) {
        for (int i = 0; i < numFrames * 2; ++i) {
            output[i] = input[i];
        }
        return;
    }
    
    // SIGNAL PASSTHROUGH: test signal → output directly, no processing pipeline.
    // The test signal is written to output[], the inputRing/outputRing are not touched,
    // and execution falls through to the recording block so --record captures the result.
    bool hadUnderrun = false;
    int underrunCount = 0;
    int ringAvail = 0;
    float outGainVal = outGain;
    
    if (m_signalPassthrough && m_useTestSignal && !m_testSignalData.empty()) {
        for (int i = 0; i < numFrames * 2; ++i) {
            float sample = m_testSignalData[m_testSignalReadPos] * inGain * outGainVal;
            m_testSignalReadPos = (m_testSignalReadPos + 1) % m_testSignalData.size();
            output[i] = sample;
        }
    } else if (m_signalPassthrough && m_audioFilePlayer.isLoaded()) {
        // Direct audio file → output (no ring buffers, no underruns).
        // Uses pre-allocated m_ptBufL/R — NEVER heap-allocate on the audio thread.
        int safeFrames = std::min(numFrames, static_cast<int>(m_ptBufL.size()));
        int got = m_audioFilePlayer.read(m_ptBufL.data(), m_ptBufR.data(), safeFrames);
        float gainProduct = inGain * outGainVal;
        for (int i = 0; i < got; ++i) {
            output[i * 2]     = m_ptBufL[i] * gainProduct;
            output[i * 2 + 1] = m_ptBufR[i] * gainProduct;
        }
        // Zero-fill any remainder (EOF without loop, or numFrames > pre-alloc)
        for (int i = got; i < numFrames; ++i) {
            output[i * 2]     = 0.0f;
            output[i * 2 + 1] = 0.0f;
        }
        // Auto-stop: read() sets isPlaying()=false when EOF is reached without looping.
        // load() auto-sets isPlaying()=true, so this only triggers after real EOF.
        if (!m_audioFilePlayer.isPlaying() && !m_audioFilePlayer.getLoop()) {
            std::cout << "[Passthrough-Direct] File playback complete, stopping..." << std::endl;
            m_shouldStop = true;
        }
    } else {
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
    ringAvail = static_cast<int>(m_outputRing.available());
    m_diagOutputRingAtPull.store(ringAvail / 2, std::memory_order_relaxed);
    int currentMin = m_minRingAvail.load();
    int currentMax = m_maxRingAvail.load();
    if (ringAvail < currentMin) m_minRingAvail.store(ringAvail);
    if (ringAvail > currentMax) m_maxRingAvail.store(ringAvail);
    
    // Pop output samples from ring buffer with gain
    // On underrun, output clean zeros (easily detectable in recordings)
    for (int i = 0; i < numFrames * 2; ++i) {
        float sample;
        if (!m_outputRing.pop(sample)) {
            output[i] = 0.0f;
            hadUnderrun = true;
            underrunCount++;
        } else {
            float out = sample * outGainVal;
            m_lastOutputSample[i & 1] = out;
            output[i] = out;
        }
    }
    } // end else (normal pipeline path)
    
    if (hadUnderrun) {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_startTime).count();
        
        // Check if we're still in the startup grace period
        // Underruns during startup are expected — the pipeline isn't producing audio
        // until TouchDesigner connects via Spout, which can take tens of seconds.
        // Grace period stays active until we've received our first spectral frame.
        if (m_inStartupGracePeriod.load(std::memory_order_relaxed)) {
            if (!m_hasReceivedSpectral || elapsed < STARTUP_GRACE_PERIOD_MS) {
                // Still waiting for TD or within minimum grace period:
                // count separately, don't treat as operational underrun
                m_startupUnderruns++;
            } else {
                // TD is connected and minimum grace period elapsed — real underrun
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
        // End grace period early once TD is connected and we have clean callbacks.
        // Don't end grace until m_hasReceivedSpectral is true — before that, the
        // pipeline can't produce real audio, so clean callbacks are just silence.
        if (m_inStartupGracePeriod.load(std::memory_order_relaxed) && m_hasReceivedSpectral) {
            static int cleanCallbackCount = 0;
            cleanCallbackCount++;
            if (cleanCallbackCount > 10) {  // ~20ms of clean audio after TD connected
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
    
    // Push record payload to dedicated writer ring: [inL,inR,outL,outR] per frame
    if ((m_sampleLogActive && m_sampleLog.is_open()) || (m_wavWriter && m_wavWriter->isOpen())) {
        for (int i = 0; i < numFrames; ++i) {
            float inL;
            float inR;
            if (m_useTestSignal && !m_testSignalData.empty()) {
                size_t basePos = (m_testSignalReadPos + m_testSignalData.size() - numFrames * 2 + i * 2) % m_testSignalData.size();
                inL = m_testSignalData[basePos] * inGain;
                inR = m_testSignalData[(basePos + 1) % m_testSignalData.size()] * inGain;
            } else {
                inL = input[i * 2] * inGain;
                inR = input[i * 2 + 1] * inGain;
            }

            float outL = output[i * 2];
            float outR = output[i * 2 + 1];

            // Ensure room for the full [inL, inR, outL, outR] frame
            // to prevent partial pushes that misalign the writer thread.
            if (m_recordRing.freeSpace() < 4) {
                m_recordDrops++;
                continue;  // Skip this frame entirely — ring is full
            }
            m_recordRing.push(inL);
            m_recordRing.push(inR);
            m_recordRing.push(outL);
            m_recordRing.push(outR);
        }
    }

    // Measure and store callback wall-clock duration for diagnostic logging
    m_diagCallbackDurationMs.store(
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - cbStart).count(),
        std::memory_order_relaxed);
}

void Application::writerThread() {
    std::vector<float> packet;
    packet.reserve(4096);
    std::vector<float> wavInterleaved;
    wavInterleaved.reserve(2048);

    while (!m_writerShouldStop.load(std::memory_order_acquire)) {
        float value;
        while (m_recordRing.pop(value)) {
            packet.push_back(value);
        }

        if (packet.size() < 4) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        size_t frameCount = packet.size() / 4;
        wavInterleaved.clear();
        wavInterleaved.reserve(frameCount * 2);
        
        // Separate vector for input audio recording
        std::vector<float> inputInterleaved;
        if (m_inputWavWriter && m_inputWavWriter->isOpen()) {
            inputInterleaved.reserve(frameCount * 2);
        }

        for (size_t i = 0; i < frameCount; ++i) {
            size_t base = i * 4;
            float inL = packet[base + 0];
            float inR = packet[base + 1];
            float outL = packet[base + 2];
            float outR = packet[base + 3];

            if (m_sampleLogActive && m_sampleLog.is_open()) {
                m_sampleLog << m_sampleLogCounter << ","
                            << inL << "," << inR << ","
                            << outL << "," << outR << "\n";
                m_sampleLogCounter++;
            }

            wavInterleaved.push_back(outL);
            wavInterleaved.push_back(outR);
            
            // Record input audio separately if enabled
            if (m_inputWavWriter && m_inputWavWriter->isOpen()) {
                inputInterleaved.push_back(inL);
                inputInterleaved.push_back(inR);
            }
        }

        if (!wavInterleaved.empty() && m_wavWriter && m_wavWriter->isOpen()) {
            m_wavWriter->write(wavInterleaved.data(), static_cast<int>(wavInterleaved.size() / 2));
        }
        
        // Write input audio to separate file
        if (!inputInterleaved.empty() && m_inputWavWriter && m_inputWavWriter->isOpen()) {
            m_inputWavWriter->write(inputInterleaved.data(), static_cast<int>(inputInterleaved.size() / 2));
        }

        // Keep any remaining partial frame data for the next iteration
        packet.erase(packet.begin(), packet.begin() + frameCount * 4);
    }

    // Final drain — flush any remaining data from the ring after stop signal
    packet.clear();
    float value;
    while (m_recordRing.pop(value)) {
        packet.push_back(value);
    }

    if (packet.size() >= 4) {
        size_t frameCount = packet.size() / 4;
        wavInterleaved.clear();
        wavInterleaved.reserve(frameCount * 2);

        std::vector<float> inputInterleaved;
        if (m_inputWavWriter && m_inputWavWriter->isOpen()) {
            inputInterleaved.reserve(frameCount * 2);
        }

        for (size_t i = 0; i < frameCount; ++i) {
            size_t base = i * 4;
            float inL = packet[base + 0];
            float inR = packet[base + 1];
            float outL = packet[base + 2];
            float outR = packet[base + 3];

            if (m_sampleLogActive && m_sampleLog.is_open()) {
                m_sampleLog << m_sampleLogCounter << ","
                            << inL << "," << inR << ","
                            << outL << "," << outR << "\n";
                m_sampleLogCounter++;
            }

            wavInterleaved.push_back(outL);
            wavInterleaved.push_back(outR);

            if (m_inputWavWriter && m_inputWavWriter->isOpen()) {
                inputInterleaved.push_back(inL);
                inputInterleaved.push_back(inR);
            }
        }

        if (!wavInterleaved.empty() && m_wavWriter && m_wavWriter->isOpen()) {
            m_wavWriter->write(wavInterleaved.data(), static_cast<int>(wavInterleaved.size() / 2));
        }
        if (!inputInterleaved.empty() && m_inputWavWriter && m_inputWavWriter->isOpen()) {
            m_inputWavWriter->write(inputInterleaved.data(), static_cast<int>(inputInterleaved.size() / 2));
        }
    }
}

// SEH wrapper: isolates Spout sendFrame from transportThread's C++ unwind frames.
// transportThread() holds a VisualFrame (destructor in scope), so __try/__except
// cannot be used there directly (MSVC C2712). This plain helper has no C++ objects
// with destructors, making __try/__except legal.
// Returns 0 on success, or the Windows SEH exception code on a DirectX/CUDA fault.
static DWORD sendSpoutFrameSEH(SpoutTransport* transport, const VisualFrame* frame)
{
    __try {
        transport->sendFrame(*frame);
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        fprintf(stderr, "[transportThread] SEH in Spout sendFrame: 0x%08lX on thread %lu\n",
                (unsigned long)GetExceptionCode(), GetCurrentThreadId());
        return GetExceptionCode();
    }
}

// ============================================================================
// Transport Thread — handles send I/O independently from the audio pipeline.
// The processing thread pushes encoded VisualFrames to m_transportSendQueue;
// this thread pops them and calls sendFrame() on all active transports so that
// GPU texture uploads / shared-memory writes never block the audio FFT loop.
// ============================================================================
void Application::transportThread() {
    // Capture transport thread ID for diagnostic logging
    m_transportThreadId.store(
        static_cast<uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id())),
        std::memory_order_relaxed);

    m_transportReady.store(true, std::memory_order_release);

    // SharedMem receiver connection state (transport-thread local)
    auto lastShMemRecvAttempt = std::chrono::steady_clock::now();
    const std::string& receiveName = m_shmemRecvName;

    while (!m_transportShouldStop) {
        // ── SEND ─────────────────────────────────────────────────
        {
            std::unique_lock<std::mutex> lock(m_transportSendMutex);
            // Short wait so receive polling stays responsive
            m_transportSendCV.wait_for(lock, std::chrono::milliseconds(2),
                [this]{ return !m_transportSendQueue.empty() || m_transportShouldStop.load(); });

            if (m_transportShouldStop) break;

            if (!m_transportSendQueue.empty()) {
                VisualFrame frameToSend = std::move(m_transportSendQueue.front());
                m_transportSendQueue.pop_front();
                m_diagTransportQueueDepth.store(
                    (int)m_transportSendQueue.size(), std::memory_order_relaxed);
                lock.unlock();

                if (m_sharedMemSender && m_sharedMemSender->isConnected()) {
                    m_sharedMemSender->sendFrame(frameToSend);
                    m_transportStatus.sharedMemConnected = true;
                }
                if (m_spoutTransport && m_spoutTransport->isSenderConnected()) {
                    DWORD spoutSendSeh = sendSpoutFrameSEH(m_spoutTransport.get(), &frameToSend);
                    if (spoutSendSeh != 0) {
                        cudaGetLastError();
                    } else {
                        m_transportStatus.spoutSendConnected = true;
                    }
                }
                m_transportStatus.framesSent++;
            }
        }

        // ── RECEIVE (pre-fetch into triple-buffer queue) ─────────
        // Try SharedMem first, then Spout fallback — same priority as
        // the old inline receive but now decoupled from the audio thread.
        bool gotFrame = false;
        VisualFrame recvFrame;

        if (m_sharedMemReceiver) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                now - lastShMemRecvAttempt).count();
            if (!m_sharedMemReceiver->isConnected() && elapsed >= 1) {
                m_sharedMemReceiver->initializeReceiver(receiveName);
                lastShMemRecvAttempt = now;
            }
            if (m_sharedMemReceiver->isConnected()) {
                if (m_sharedMemReceiver->receiveFrame(recvFrame)) {
                    gotFrame = true;
                    m_transportStatus.spoutReceiveConnected = true;
                }
            }
        }

        if (!gotFrame && m_spoutTransport) {
            if (m_spoutTransport->receiveFrame(recvFrame)) {
                gotFrame = true;
                m_transportStatus.spoutReceiveConnected = true;
            }
        }

        if (gotFrame) {
            std::lock_guard<std::mutex> rlock(m_transportRecvMutex);
            if (static_cast<int>(m_transportRecvQueue.size()) >= k_transportQueueMax)
                m_transportRecvQueue.pop_front();  // drop oldest if backed up
            m_transportRecvQueue.push_back(std::move(recvFrame));
            m_transportRecvCV.notify_one();
        }
    }

    m_transportReady.store(false, std::memory_order_release);
}

// ---------------------------------------------------------------------------
// SEH wrapper: isolates CUDA decode from processingThread's C++ unwind frames.
// processingThread() has many C++ objects with destructors, so __try/__except
// cannot be used there directly (MSVC C2712). This plain-C helper has no
// C++ objects with destructors, making __try/__except legal.
// Returns 0 on success, or the Windows SEH exception code on a GPU fault.
// ---------------------------------------------------------------------------
static DWORD decodeSharedMemSEH(SpectralProcessor*    sp,
                                const float*          pixels,
                                int                   width,
                                int                   height,
                                const EncodingParams* params,
                                bool*                 pOk)
{
    __try {
        *pOk = sp->decodeVisualAndSetFrame(pixels, width, height, *params);
        return 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        fprintf(stderr, "[decodeSharedMemSEH] SEH exception: 0x%08lX on thread %lu\n",
                (unsigned long)GetExceptionCode(), GetCurrentThreadId());
        return GetExceptionCode();
    }
}

void Application::processingThread() {
    // Capture processing thread ID for diagnostic logging
    m_processingThreadId.store(
        static_cast<uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id())),
        std::memory_order_relaxed);

    std::vector<float> leftIn(4096);
    std::vector<float> rightIn(4096);
    std::vector<float> leftOut(4096);
    std::vector<float> rightOut(4096);

    std::string receiveName = "AVA 10.3_Return.shmem";

    // Track audio-file playback start time so we can report elapsed wall time
    // when the file finishes.  Used by automated tests to verify correct speed.
    auto   filePlaybackStart = std::chrono::steady_clock::now();
    bool   fileWasPlaying    = false;
    bool   fileTimingStarted = false;
    
    while (!m_shouldStop) {
        try {
        // Check if we should pause for parameter changes (race condition prevention)
        if (m_pauseProcessing.load(std::memory_order_acquire)) {
            m_processingActive.store(false, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        m_processingActive.store(true, std::memory_order_release);

        // [FIX 1] Pop synthesized samples from the PREVIOUS hop BEFORE entering the
        // transport wait.  The transport receive (TD → AVA round-trip) can stall for
        // 10–70 ms; by filling the output ring here we guarantee the audio callback
        // always has samples regardless of transport jitter or CUDA interop stalls.
        {
            int prevAvail = m_spectralProcessor->popSamples(leftOut.data(), rightOut.data(),
                                                             m_settings.getEffectiveHopSize());
            if (prevAvail > 0) {
                float outputPeakL = 0.0f, outputPeakR = 0.0f;
                for (int i = 0; i < prevAvail; ++i) {
                    if (std::abs(leftOut[i]) > outputPeakL) outputPeakL = std::abs(leftOut[i]);
                    if (std::abs(rightOut[i]) > outputPeakR) outputPeakR = std::abs(rightOut[i]);
                    m_outputRing.push(leftOut[i]);
                    m_outputRing.push(rightOut[i]);
                }
                float oldPeakL = m_diagOutputPeakL.load(std::memory_order_relaxed);
                float oldPeakR = m_diagOutputPeakR.load(std::memory_order_relaxed);
                constexpr float decayRate = 0.95f;
                m_diagOutputPeakL.store(std::max(outputPeakL, oldPeakL * decayRate), std::memory_order_relaxed);
                m_diagOutputPeakR.store(std::max(outputPeakR, oldPeakR * decayRate), std::memory_order_relaxed);
                m_diagOutputClipped.store(std::max(outputPeakL, outputPeakR) >= 0.999f, std::memory_order_relaxed);
            }
        }

        auto frameStart = std::chrono::high_resolution_clock::now();
        
        // SIGNAL PASSTHROUGH for audio files: read file → outputRing directly,
        // bypass all FFT/encode/Spout/decode processing.
        // Clock off the output ring: keep it at least half full so the callback
        // never underruns, but don't overfill so we don't run ahead of real-time.
        if (m_signalPassthrough && m_useAudioFile && m_audioFilePlayer.isLoaded()) {
            // [RACE-FIX] The audio callback reads from AudioFilePlayer directly
            // into output[].  Do NOT read from AudioFilePlayer here — the two
            // threads would race on the same read cursor, causing zero-injection
            // gaps and sample offsets in the recording.
            // We only drain the input ring (to prevent overflow) and track
            // playback completion for auto-stop / timing.
            { float tmp; while (m_inputRing.pop(tmp)) {} }

            // Track file playback completion (isPlaying() is read-only, no race)
            bool nowPlaying = m_audioFilePlayer.isPlaying();
            if (!fileTimingStarted && nowPlaying) {
                filePlaybackStart = std::chrono::steady_clock::now();
                fileTimingStarted = true;
            }
            if (fileTimingStarted && fileWasPlaying && !nowPlaying) {
                double elapsed = std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - filePlaybackStart).count();
                std::cout << "AUDIO_FILE_PLAYBACK_COMPLETE elapsed_sec=" << elapsed << std::endl;
            }
            fileWasPlaying = nowPlaying;

            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;  // Skip all processing
        }
        
        // Collect samples from ring buffer
        // CRITICAL: Don't push more samples than the spectral processor needs
        // for the next frame. Overshooting causes analysis/synthesis hop mismatch
        // which breaks COLA reconstruction (variable analysis hop vs fixed synthesis hop).
        int samplesAvailable = static_cast<int>(m_inputRing.available() / 2);
        int maxPush = m_spectralProcessor->samplesNeeded();
        int effectiveHopSize = m_settings.getEffectiveHopSize();
        int samplesToProcess = std::min({samplesAvailable, effectiveHopSize, maxPush});
        
        // Track audio buffer usage for diagnostics
        m_diagAudioBufferUsed.store(samplesAvailable, std::memory_order_relaxed);
        
        if (samplesToProcess > 0) {
            // Deinterleave and track input peak before FFT
            // Source: live device ring buffer OR audio file player
            float inputPeakBeforeFFT = 0.0f;
            
            if (m_useAudioFile && m_audioFilePlayer.isLoaded()) {
                // File playback path: read from AudioFilePlayer.
                // The ring buffer is filled by the live audio callback at the
                // WASAPI device rate (e.g. 48 kHz) but is not consumed here.
                // If we never drain it, it fills to capacity (~0.68 s) and then
                // the processing loop spins at CPU speed instead of being clocked
                // by the audio device, causing the file to play back much faster
                // than real-time.  Drain the same number of frames we are about
                // to read from the file so the ring stays synchronised with the
                // device clock and the file advances at the correct playback rate.
                int got = m_audioFilePlayer.read(leftIn.data(), rightIn.data(), samplesToProcess);
                for (int i = 0; i < got; ++i) {
                    float maxSample = std::max(std::abs(leftIn[i]), std::abs(rightIn[i]));
                    if (maxSample > inputPeakBeforeFFT) inputPeakBeforeFFT = maxSample;
                }
                // Zero-pad if fewer frames were returned (e.g. EOF when not looping)
                for (int i = got; i < samplesToProcess; ++i) {
                    leftIn[i] = 0.0f;
                    rightIn[i] = 0.0f;
                }
                // Drain the ring buffer to keep it from overflowing.
                // samplesToProcess <= samplesAvailable so pops are guaranteed to succeed.
                for (int i = 0; i < samplesToProcess; ++i) {
                    float l = 0.0f, r = 0.0f;
                    m_inputRing.pop(l);
                    m_inputRing.pop(r);
                }

                // Track file playback timing for automated tests.
                bool nowPlaying = m_audioFilePlayer.isPlaying();
                if (!fileTimingStarted && nowPlaying) {
                    filePlaybackStart  = std::chrono::steady_clock::now();
                    fileTimingStarted  = true;
                }
                if (fileTimingStarted && fileWasPlaying && !nowPlaying) {
                    double elapsed = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - filePlaybackStart).count();
                    // Structured token so the test harness can grep for it reliably.
                    std::cout << "AUDIO_FILE_PLAYBACK_COMPLETE elapsed_sec=" << elapsed << std::endl;
                    // Auto-stop when file finishes (non-looping) in bypass-all mode
                    if ((m_settings.bypassAll || m_settings.codecTest) && !m_audioFilePlayer.getLoop()) {
                        std::cout << "[BypassAll] File playback complete, stopping..." << std::endl;
                        m_shouldStop = true;
                    }
                }
                fileWasPlaying = nowPlaying;
            } else {
                // Live device path: read from input ring buffer
                for (int i = 0; i < samplesToProcess; ++i) {
                    float l, r;
                    m_inputRing.pop(l);
                    m_inputRing.pop(r);
                    leftIn[i] = l;
                    rightIn[i] = r;
                    float maxSample = std::max(std::abs(l), std::abs(r));
                    if (maxSample > inputPeakBeforeFFT) inputPeakBeforeFFT = maxSample;
                }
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
                auto pvT0 = std::chrono::high_resolution_clock::now();
                m_phaseVocoderL->analyzePhases(magsL.data(), phasesL.data(), static_cast<int>(numBins));
                m_phaseVocoderR->analyzePhases(magsR.data(), phasesR.data(), static_cast<int>(numBins));
                float pvAnalysisMs = std::chrono::duration<float, std::milli>(
                    std::chrono::high_resolution_clock::now() - pvT0).count();
                m_diagPhaseVocoderTimeMs.store(pvAnalysisMs, std::memory_order_relaxed);
                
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
            if (!m_settings.bypassAll && !m_settings.codecTest) {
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
                
                // Output metrics collected inline by the encode loop (no separate pixel scan)
                float maxSat = 0.0f;
                float dominantHue = 0.0f;
                
                // Get current encoding params (protected by mutex in main thread)
                EncodingParams params;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    params = m_encodingParams;
                }
                
                HSVEncoder::encode(encodeFrame, m_sendFrame,
                                   m_settings.imageWidth, m_settings.imageHeight, params,
                                   &maxSat, &dominantHue);
                
                auto encodeEnd = std::chrono::high_resolution_clock::now();
                float encodeMs = std::chrono::duration<float, std::milli>(encodeEnd - encodeStart).count();
                m_diagEncodeTimeMs.store(encodeMs, std::memory_order_relaxed);
                
                // maxSat and dominantHue are now returned directly from the encode loop —
                // no separate O(W*H) pixel scan needed.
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
                // bypassAll: Direct FFT -> IFFT internal loopback (tests spectral analysis/synthesis).
                // Skip transport/encode/decode, synthesize directly from the spectral frame
                // already obtained by getFrame() at the top of this block.
                // Do NOT call isFrameReady()/getFrame() again — the frame was already consumed.
                m_spectralProcessor->setProcessedFrame(spectralFrame);
                received = true;
                m_transportStatus.framesReceived++;
                if (!m_hasReceivedSpectral) {
                    m_hasReceivedSpectral = true;
                }
            }
            else if (m_settings.codecTest) {
                // codecTest: Encode HSV -> Decode HSV native loopback (no Spout/TD).
                // m_sendFrame was already populated by HSVEncoder::encode above.
                // Now we immediately decode it back without transport:
                EncodingParams gpuParams;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    gpuParams = m_decodeParams;
                }
                bool bypassDecodeOk = false;
                DWORD bypassSehCode = decodeSharedMemSEH(m_spectralProcessor.get(),
                                                         m_sendFrame.pixels.data(),
                                                         m_sendFrame.width, m_sendFrame.height,
                                                         &gpuParams, &bypassDecodeOk);
                if (bypassSehCode != 0) {
                    std::cerr << "[processingThread] GPU decode SEH (codecTest): 0x"
                              << std::hex << bypassSehCode << std::dec << std::endl;
                    cudaGetLastError();
                } else if (!bypassDecodeOk) {
                    std::cerr << "[processingThread] GPU decode returned false (codecTest)\n";
                }
                received = true;
                m_transportStatus.framesReceived++;
                if (!m_hasReceivedSpectral) {
                    m_hasReceivedSpectral = true;
                }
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

                    // Receive via Spout CPU staging, then GPU decode.
                    // Spout uses keyed-mutex shared textures that cannot be registered
                    // with cudaGraphicsD3D11RegisterResource, so we receive CPU pixels
                    // then upload via decodeSharedMemSEH (same as SharedMemory path).
                    if (m_spoutTransport->receiveFrame(receivedFrame)) {
                        received = true;
                        m_transportStatus.spoutReceiveConnected = true;
                        EncodingParams gpuParams;
                        {
                            std::lock_guard<std::mutex> encLock(m_encodingMutex);
                            gpuParams = m_decodeParams;
                        }
                        bool bypassDecodeOk = false;
                        DWORD bypassSehCode = decodeSharedMemSEH(m_spectralProcessor.get(),
                                                                 receivedFrame.pixels.data(),
                                                                 receivedFrame.width, receivedFrame.height,
                                                                 &gpuParams, &bypassDecodeOk);
                        if (bypassSehCode != 0) {
                            std::cerr << "[processingThread] Spout decode SEH (bypass): 0x"
                                      << std::hex << bypassSehCode << std::dec << std::endl;
                            cudaGetLastError();
                        } else if (!bypassDecodeOk) {
                            std::cerr << "[processingThread] GPU decode returned false (bypass)\n";
                        }
                    }
                }
                m_newSendFrame = true;
            }
            else {
                // NORMAL MODE: Send to TD, receive from TD return channel
                auto transportStart = std::chrono::high_resolution_clock::now();
                
                // Push encoded frame to the transport thread (non-blocking).
                // The transport thread calls sendFrame() on SharedMemory + Spout so
                // GPU texture uploads never stall the audio processing loop.
                {
                    std::lock_guard<std::mutex> tlock(m_transportSendMutex);
                    if (static_cast<int>(m_transportSendQueue.size()) >= k_transportQueueMax)
                        m_transportSendQueue.pop_front();   // drop oldest frame if backed up
                    m_transportSendQueue.push_back(m_sendFrame);
                    m_transportSendCV.notify_one();
                }
                m_newSendFrame = true;
                
                // Pop the latest pre-fetched frame from the transport thread's
                // receive queue. This decouples D3D11 staging stalls from the
                // audio processing loop — the transport thread continuously
                // receives and buffers frames in the background.
                {
                    std::unique_lock<std::mutex> rlock(m_transportRecvMutex);
                    // Wait briefly — if no frame arrives within ~4ms, proceed
                    // (the audio thread must not block for long).
                    m_transportRecvCV.wait_for(rlock, std::chrono::milliseconds(4),
                        [this]{ return !m_transportRecvQueue.empty(); });
                    
                    if (!m_transportRecvQueue.empty()) {
                        // Take the LATEST frame, discard older ones
                        receivedFrame = std::move(m_transportRecvQueue.back());
                        m_transportRecvQueue.clear();
                        received = true;
                    }
                }
                
                if (received) {
                    EncodingParams gpuParams;
                    {
                        std::lock_guard<std::mutex> encLock(m_encodingMutex);
                        gpuParams = m_decodeParams;
                    }
                    bool decodeOk = false;
                    DWORD sehCode = decodeSharedMemSEH(
                        m_spectralProcessor.get(),
                        receivedFrame.pixels.data(),
                        receivedFrame.width, receivedFrame.height,
                        &gpuParams, &decodeOk);
                    if (sehCode != 0) {
                        std::cerr << "[processingThread] GPU decode SEH: 0x"
                                  << std::hex << sehCode << std::dec << std::endl;
                        cudaGetLastError();
                    } else if (!decodeOk) {
                        std::cerr << "[processingThread] GPU decode returned false\n";
                    }
                }
                
                auto transportEnd = std::chrono::high_resolution_clock::now();
                float transportMs = std::chrono::duration<float, std::milli>(transportEnd - transportStart).count();
                m_diagTransportTimeMs.store(transportMs, std::memory_order_relaxed);
            }
            
            if (received) {
                    // GPU decode path: decodeVisualAndSetFrame() already ran IFFT + overlap-add.
                    if (!m_hasReceivedSpectral) {
                        m_hasReceivedSpectral = true;
                    }
                    m_transportStatus.framesReceived++;
                    // Compute diagnostics and update receive display from CPU pixels if available
                    // (SharedMemory path provides CPU pixels; Spout GPU path does not).
                    if (!receivedFrame.pixels.empty()) {
                        float recvMaxSat = 0.0f;
                        float recvDominantHue = 0.0f;
                        float recvMaxVal = 0.0f;
                        for (size_t pi = 0; pi < receivedFrame.pixels.size(); pi += 4) {
                            float r = receivedFrame.pixels[pi];
                            float g = receivedFrame.pixels[pi + 1];
                            float b = receivedFrame.pixels[pi + 2];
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
                        // Use the same hue→freq mapping as the GPU decode kernel
                        float outputFreq = HSVEncoder::hueToFreq(recvDominantHue, m_decodeParams);
                        m_diagOutputDominantFreq.store(outputFreq, std::memory_order_relaxed);
                        m_diagOutputDominantHue.store(recvDominantHue, std::memory_order_relaxed);
                        {
                            std::lock_guard<std::mutex> lock(m_frameMutex);
                            m_receiveFrame = receivedFrame;
                        }
                        m_newReceiveFrame = true;
                    } else {
                        m_newReceiveFrame = false;  // Spout GPU path — no CPU pixels available
                    }
            } else {
                // NO TD RECEIVE — hold last frame instead of injecting silence.
                // Repeating the previous overlap-add output keeps audio flowing
                // with the most recent spectral content rather than cutting to zero.
                // This is critical: at ~43 fps encode rate, TD return frames may
                // not arrive every iteration, and injecting silence on each miss
                // destroys ~30% of the audio and causes 480-sample dropouts.
                m_spectralProcessor->repeatLastFrame();
                
                m_newReceiveFrame = false;
                
                static bool waitingLogged = false;
                if (!waitingLogged && !m_hasReceivedSpectral) {
                    std::cout << "[INFO] Waiting for TD return channel - holding last frame\n";
                    std::cout << "       Ensure TD is sending to: " << m_settings.bypassSpout 
                              << " or configure receiver name in GUI\n";
                    waitingLogged = true;
                }
            }
        }
        
        // [FIX 1] Output ring push moved to top of loop (before transport wait) — see above.
        // leftOut/rightOut still contain the previous hop's IFFT data for diagnostics below.
        int available = 0;  // zero — pop already done at top of loop

        // Track audio diagnostics
        static int debugOutputCounter = 0;
        static float maxOutputSample = 0.0f;
        static uint64_t lastReportedUnderruns = 0;
        static uint64_t lastReportedOverruns = 0;
        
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
                          << " (expected before TD connects, min " << STARTUP_GRACE_PERIOD_MS << "ms grace)\n";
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
        
        // Output ring push and peak metering are handled at the top of the loop (Fix 1).

        // Calculate processing time
        auto frameEnd = std::chrono::high_resolution_clock::now();
        m_metrics.fftTimeMs = m_spectralProcessor->getLastFFTTimeMs();
        m_metrics.totalLatencyMs = std::chrono::duration<double, std::milli>(frameEnd - frameStart).count();
        
        // Don't spin - sleep a bit
        std::this_thread::sleep_for(std::chrono::microseconds(100));
        } catch (const std::exception& e) {
            std::cerr << "[processingThread] Exception (continuing): " << e.what() << std::endl;
            // Do not set m_shouldStop — log and keep running
        } catch (...) {
            std::cerr << "[processingThread] Unknown exception in processingThread (continuing)" << std::endl;
            // Do not set m_shouldStop — log and keep running
        }
    }
}

void Application::run() {
    if (!m_audioEngine) return;
    
    m_running = true;
    m_shouldStop = false;

    m_writerShouldStop.store(false, std::memory_order_release);
    m_writerThread = std::thread(&Application::writerThread, this);
    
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
    
    // Pre-fill output ring buffer to prevent startup underruns.
    // In direct passthrough mode, the outputRing is not used (audio file is read
    // directly in the audio callback), so just fill with silence as a safety net.
    // For normal pipeline mode with audio file: fill with actual audio data
    // so the recording has no leading silence.
    // For normal mode without audio file: fill with silence.
    if ((m_signalPassthrough || m_settings.bypassAll || m_settings.codecTest) && m_useAudioFile && m_audioFilePlayer.isLoaded()) {
        // Direct passthrough / bypass-all: don't consume audio file data for ring pre-fill.
        // The audioCallback reads directly from AudioFilePlayer (passthrough)
        // or we want the WOLA output perfectly aligned without file-prefill pollution.
        std::cout << "Pre-filling output buffer with " << RING_BUFFER_PREFILL_SAMPLES
                  << " samples of silence (direct passthrough / bypass-all mode)...\n";
        for (int i = 0; i < RING_BUFFER_PREFILL_SAMPLES * 2; ++i) {
            m_outputRing.push(0.0f);
        }
    } else if (m_useAudioFile && m_audioFilePlayer.isLoaded()) {
        std::cout << "Pre-filling output buffer with " << RING_BUFFER_PREFILL_SAMPLES
                  << " samples from audio file...\n";
        std::vector<float> pfL(RING_BUFFER_PREFILL_SAMPLES);
        std::vector<float> pfR(RING_BUFFER_PREFILL_SAMPLES);
        int got = m_audioFilePlayer.read(pfL.data(), pfR.data(), RING_BUFFER_PREFILL_SAMPLES);
        for (int i = 0; i < got; ++i) {
            m_outputRing.push(pfL[i]);
            m_outputRing.push(pfR[i]);
        }
        for (int i = got; i < RING_BUFFER_PREFILL_SAMPLES; ++i) {
            m_outputRing.push(0.0f);
            m_outputRing.push(0.0f);
        }
    } else {
        std::cout << "Pre-filling output buffer with " << RING_BUFFER_PREFILL_SAMPLES
                  << " samples of silence...\n";
        for (int i = 0; i < RING_BUFFER_PREFILL_SAMPLES * 2; ++i) {
            m_outputRing.push(0.0f);
        }
    }
    
    std::cout << "Output ring buffer level: " << m_outputRing.available() << " samples\n";
    
    // Reset startup tracking state
    m_inStartupGracePeriod.store(true, std::memory_order_relaxed);
    m_startupUnderruns.store(0, std::memory_order_relaxed);
    m_outputUnderruns.store(0, std::memory_order_relaxed);
    
    // Start processing thread BEFORE audio to allow it to start filling the ring buffer
    m_processThread = std::thread(&Application::processingThread, this);
    
    // Elevate processing thread priority so audio FFT loop is not preempted by UI/IO threads.
#if defined(_WIN32)
    SetThreadPriority(m_processThread.native_handle(), THREAD_PRIORITY_HIGHEST);
#endif
    
    // Start transport thread — handles Spout/SharedMemory sends asynchronously
    m_transportShouldStop.store(false, std::memory_order_relaxed);
    m_transportThread = std::thread(&Application::transportThread, this);
    // Transport thread at above-normal priority (I/O bound, not audio critical)
#if defined(_WIN32)
    SetThreadPriority(m_transportThread.native_handle(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
    
    // Give processing thread time to start producing samples.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    
    std::cout << "Output ring buffer after processing startup: " 
              << m_outputRing.available() << " samples\n";
    
    // Pre-fill output ring with silence to cover the OLA overlap delay.
    // The processing thread needs (fftSize - hopSize) = 3072 input samples through
    // the OLA pipeline before producing its first output. Meanwhile the audio callback
    // starts pulling immediately. Pre-filling with silence prevents startup underruns.
    {
        int preFillSamples = m_settings.fftSize * 2;  // stereo interleaved: fftSize frames
        int pushed = 0;
        for (int i = 0; i < preFillSamples; ++i) {
            if (m_outputRing.push(0.0f)) pushed++;
            else break;
        }
        std::cout << "Pre-filled output ring with " << pushed << " silence samples ("
                  << (pushed / 2) << " stereo frames)\n";
    }
    
    // Set the start time just before starting audio for accurate grace period timing
    m_startTime = std::chrono::steady_clock::now();
    
    // Start audio
    m_audioEngine->start();
    
    std::cout << "Audio engine started. Startup grace period: active until first TD frame (min " 
              << STARTUP_GRACE_PERIOD_MS << "ms)\n";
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
            
            // Auto-select Hi-Fi Cable Input as default output
            if (guiState.outputDevices[i].name.find("Hi-Fi Cable Input") != std::string::npos &&
                guiState.selectedOutputDevice < 0) {
                guiState.selectedOutputDevice = static_cast<int>(i);
                std::cout << "      ^ Auto-selected as default output\n";
            }
        }
        std::cout << "\n";
        
        // Do NOT restart the engine here — it was already initialized with
        // the correct preferred devices during Application::initialize().
        // We only update the GUI selection indices so the dropdowns show
        // the right device names.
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
            guiState.audioBackendStatusIsError = false;
            guiState.asioAvailable = AudioEngine::isAsioAvailable();
            if (m_audioEngine->getActiveBackend() == AudioEngine::Backend::ASIO) {
                guiState.audioBackendStatus = "Active: ASIO";
            } else if (m_settings.audioBackend == AudioBackend::ASIO && !guiState.asioAvailable) {
                // ASIO was requested but no drivers installed — informational, not an error
                guiState.audioBackendStatus = "ASIO not installed — using WASAPI";
            } else if (m_settings.audioBackend == AudioBackend::ASIO && guiState.asioAvailable) {
                // ASIO drivers present but init failed — this is a real error
                const std::string& lastError = m_audioEngine->getLastAsioError();
                guiState.audioBackendStatusIsError = true;
                guiState.audioBackendStatus = lastError.empty() ? "ASIO init failed" : lastError;
            } else {
                guiState.audioBackendStatus = "Active: WASAPI";
            }
            
            // Update atomic gain/bypass values from GUI (thread-safe for audio callback)
            m_inputGain.store(guiState.inputGain, std::memory_order_relaxed);
            m_outputGain.store(guiState.outputGain, std::memory_order_relaxed);
            m_bypassProcessing.store(guiState.bypassProcessing, std::memory_order_relaxed);
            
            // Update advanced processing options
            m_usePhaseVocoder = guiState.usePhaseVocoder;
            m_useMultiResolution = guiState.useMultiResolution;
            m_settings.lowLatencyMode = guiState.lowLatencyMode;
            m_settings.hybridBlendFactor = guiState.hybridBlendFactor;
            m_settings.tdFpsTarget = std::max(1.0f, guiState.tdFpsTarget);
            m_settings.interpolateSpectralFrames = guiState.interpolateSpectralFrames;

            if (guiState.asioControlPanelRequested) {
                guiState.asioControlPanelRequested = false;
                m_audioEngine->openAsioControlPanel();
            }

            if (guiState.audioBackendChanged) {
                guiState.audioBackendChanged = false;
                m_settings.audioBackend = (guiState.audioBackendIndex == 0) ? AudioBackend::ASIO : AudioBackend::WASAPI;
                guiState.audioDeviceChanged = true;
            }
            
            // Handle processing options change (reset state if needed)
            if (guiState.processingOptionsChanged) {
                guiState.processingOptionsChanged = false;
                // Sync toggles from GUI into application state
                m_usePhaseVocoder    = guiState.usePhaseVocoder;
                m_useMultiResolution = guiState.useMultiResolution;
                m_settings.hybridBlendFactor = guiState.hybridBlendFactor;
                std::cout << "\n=== Processing Options Changed ===\n";
                std::cout << "Phase Vocoder: "     << (m_usePhaseVocoder    ? "ON" : "OFF") << "\n";
                std::cout << "Multi-Resolution: " << (m_useMultiResolution ? "ON" : "OFF") << "\n";
                
                // Adaptive blend ON when multi-res is active (best of both worlds)
                bool adaptiveBlend = m_useMultiResolution && m_usePhaseVocoder;
                if (m_phaseVocoderL) { m_phaseVocoderL->reset(); m_phaseVocoderL->setHybridBlendFactor(m_settings.hybridBlendFactor); m_phaseVocoderL->setAdaptiveBlend(adaptiveBlend); }
                if (m_phaseVocoderR) { m_phaseVocoderR->reset(); m_phaseVocoderR->setHybridBlendFactor(m_settings.hybridBlendFactor); m_phaseVocoderR->setAdaptiveBlend(adaptiveBlend); }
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
                
                // Reinitialize audio engine with new devices (ASIO only, 5ms buffer)
                m_audioEngine = std::make_unique<AudioEngine>();
                {
                    auto inDevices  = m_audioEngine->getInputDevices();
                    auto outDevices = m_audioEngine->getOutputDevices();
                    std::string inName, outName;
                    if (inputId >= 0 && inputId < static_cast<int>(inDevices.size()))
                        inName = inDevices[inputId].name;
                    else {
                        // Search for CABLE Output by name (same logic as initial startup)
                        for (auto& d : inDevices) {
                            std::string lower = d.name;
                            std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
                            if (lower.find("cable output") != std::string::npos) { inName = d.name; break; }
                        }
                        if (inName.empty() && !inDevices.empty()) inName = inDevices[0].name;
                    }
                    if (outputId >= 0 && outputId < static_cast<int>(outDevices.size()))
                        outName = outDevices[outputId].name;
                    else {
                        for (auto& d : outDevices) if (d.isDefault) { outName = d.name; break; }
                        if (outName.empty() && !outDevices.empty()) outName = outDevices[0].name;
                    }
                    std::cerr << "[Audio] Preferred input device:  " << inName  << "\n";
                    std::cerr << "[Audio] Preferred output device: " << outName << "\n";
                    m_audioEngine->setPreferredDeviceNames(inName, outName);
                }
                AudioEngine::Backend reinitBackend =
                    (m_settings.audioBackend == AudioBackend::ASIO) ? AudioEngine::Backend::ASIO : AudioEngine::Backend::WASAPI;
                // Pass -1,-1 so initializeWASAPI uses preferred name matching
                // instead of raw indices (which may differ between enumerations).
                if (m_audioEngine->initialize(-1, -1, m_settings.sampleRate, 512, reinitBackend)) {
                    // Resize passthrough buffers before starting audio — the new
                    // WASAPI device may have a different buffer size.
                    {
                        int newBuf = m_audioEngine->getBufferSize();
                        if (static_cast<int>(m_ptBufL.size()) < newBuf) {
                            m_ptBufL.resize(newBuf, 0.0f);
                            m_ptBufR.resize(newBuf, 0.0f);
                        }
                    }
                    m_audioEngine->setCallback([this](const float* input, float* output, int numFrames) {
                        audioCallback(input, output, numFrames);
                    });
                    m_audioEngine->start();
                    std::cout << "Audio engine restarted successfully\n";
                    
                    // Update sample rate and buffer size in GUI and settings
                    int actualSampleRate = m_audioEngine->getSampleRate();
                    guiState.sampleRate = actualSampleRate;
                    guiState.audioBufferSize = m_audioEngine->getBufferSize();
                    // Keep AudioFilePlayer resampling ratio in sync with actual device SR.
                    // Without this, a 44.1k file loaded before a device restart would play
                    // at the wrong speed (step ratio stays stale).
                    m_audioFilePlayer.setTargetSampleRate(actualSampleRate);
                    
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
                        if (!m_spectralProcessor->initialize(m_settings.getEffectiveFftSize(), m_settings.getEffectiveHopSize(),
                                                              m_settings.sampleRate,
                                                              static_cast<WindowFunction>(m_settings.windowFunction))) {
                            std::cerr << "Failed to reinitialize spectral processor!\n";
                        } else {
                            std::cout << "SpectralProcessor reinitialized: FFT=" << m_settings.getEffectiveFftSize()
                                      << " Hop=" << m_settings.getEffectiveHopSize() << " SR=" << m_settings.sampleRate << "\n";
                        }
                        
                        // Resume processing thread
                        m_pauseProcessing.store(false, std::memory_order_release);
                    }
                } else {
                    const std::string& lastError = m_audioEngine->getLastAsioError();
                    guiState.audioBackendStatusIsError = true;
                    guiState.audioBackendStatus = lastError.empty() ? "Audio engine failed to initialize" : lastError;
                    std::cerr << "Failed to restart audio engine with new devices: " << guiState.audioBackendStatus << "\n";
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
                if (!m_settings.lowLatencyMode) {
                    m_settings.fftSize = newFFTSize;
                    m_settings.hopSize = newHopSize;
                }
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
                if (!m_spectralProcessor->initialize(m_settings.getEffectiveFftSize(), m_settings.getEffectiveHopSize(),
                                                      m_settings.sampleRate,
                                                      static_cast<WindowFunction>(m_settings.windowFunction))) {
                    std::cerr << "Failed to reinitialize spectral processor!\n";
                } else {
                    std::cout << "SpectralProcessor reinitialized successfully\n";
                }

                if (m_phaseVocoderL && m_phaseVocoderR) {
                    m_phaseVocoderL->initialize(m_settings.getEffectiveFftSize(), m_settings.getEffectiveHopSize(), m_settings.sampleRate);
                    m_phaseVocoderR->initialize(m_settings.getEffectiveFftSize(), m_settings.getEffectiveHopSize(), m_settings.sampleRate);
                    m_phaseVocoderL->setHybridBlendFactor(m_settings.hybridBlendFactor);
                    m_phaseVocoderR->setHybridBlendFactor(m_settings.hybridBlendFactor);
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

                // [FIX 4] Reinitialize the Spout sender after a frame resize.
                // Merely replacing the D3D11 texture inside sendFrame() leaves the
                // Spout shared-memory mapping in a degraded state: transport latency
                // rises from ~6 ms to ~13 ms and stays elevated for the remainder of
                // the session.  A full shutdown + reinit restores the baseline because
                // it recreates the shared memory block at the correct new dimensions.
                if (m_spoutTransport) {
                    std::cout << "Reinitializing Spout sender after frame resize...\n";
                    m_spoutTransport->shutdown();
                    m_spoutTransport->initializeSender(guiState.spoutSendName,
                                                       m_settings.imageWidth, m_settings.imageHeight);
                    m_spoutTransport->initializeReceiver(guiState.spoutReceiveName);
                    std::cout << "Spout reinitialized after resize\n";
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
                m_encodingParams.maxDb = guiState.maxDb;
                m_encodingParams.useLogFrequency = guiState.useLogFrequency;
                m_encodingParams.useLogYMapping = guiState.useLogYMapping;
                m_encodingParams.sampleRate = m_settings.sampleRate;
                m_encodingParams.fftSize = m_settings.getEffectiveFftSize();
                m_encodingParams.attackSmoothing = guiState.attackSmoothing;
                m_encodingParams.releaseSmoothing = guiState.releaseSmoothing;
                m_encodingParams.usePixelCountWeighting = guiState.usePixelCountWeighting;
                m_encodingParams.pixelCountExponent = guiState.pixelCountExponent;
                m_encodingParams.isExternalSource = guiState.isExternalSource;
                // Decode params: inherit structure from encode, override freq+amp ranges
                m_decodeParams = m_encodingParams;
                m_decodeParams.minFreq = guiState.synthFreqMin;
                m_decodeParams.maxFreq = guiState.synthFreqMax;
                m_decodeParams.minDb   = guiState.synthMinDb;
                m_decodeParams.maxDb   = guiState.synthMaxDb;
            }
            
            // Sync limiter settings to SpectralProcessor
            if (guiState.limiterChanged) {
                guiState.limiterChanged = false;
                if (m_spectralProcessor) {
                    int effectiveLimiter = (m_settings.bypassAll || m_settings.codecTest) ? 0 : guiState.limiterMode;
                    m_spectralProcessor->setLimiterMode(effectiveLimiter);
                    m_spectralProcessor->setLimiterThreshold(guiState.limiterThreshold);
                }
            }
            
            // Handle audio file player controls
            {
                m_useAudioFile = guiState.useAudioFile;
                
                if (guiState.audioFileChanged) {
                    guiState.audioFileChanged = false;
                    if (guiState.audioFilePath[0] != '\0') {
                        m_audioFilePlayer.setTargetSampleRate(m_settings.sampleRate);
                        m_audioFilePlayer.load(guiState.audioFilePath);
                        m_audioFilePlayer.setLoop(guiState.audioFileLoop);
                    } else {
                        m_audioFilePlayer.unload();
                    }
                }
                
                m_audioFilePlayer.setLoop(guiState.audioFileLoop);
                
                if (m_audioFilePlayer.isLoaded())
                    m_audioFilePlayer.setPlaying(guiState.audioFilePlaying);
                
                if (guiState.audioFileSeekRequested) {
                    guiState.audioFileSeekRequested = false;
                    m_audioFilePlayer.seekToFrame(guiState.audioFileSeekFrame);
                }
                
                guiState.audioFileLoaded      = m_audioFilePlayer.isLoaded();
                guiState.audioFilePlaying     = m_audioFilePlayer.isPlaying();
                guiState.audioFilePosition    = m_audioFilePlayer.getPosition();
                guiState.audioFileTotalFrames = m_audioFilePlayer.getTotalFrames();
                guiState.audioFileSampleRate  = m_audioFilePlayer.getSampleRate();
            }
            
            // Handle test signal runtime toggle
            if (guiState.testSignalChanged || m_useTestSignal != guiState.useTestSignal) {
                guiState.testSignalChanged = false;
                m_useTestSignal = guiState.useTestSignal;
                if (m_useTestSignal) {
                    if (!m_testSignalGen)
                        m_testSignalGen = std::make_unique<TestSignalGenerator>(m_settings.sampleRate);
                    auto type = static_cast<TestSignalType>(guiState.testSignalTypeIdx);
                    // Generate 60 s worth of signal (wraps via read-pos modulo)
                    m_testSignalData = m_testSignalGen->generate(
                        type, 60.0f, guiState.testSignalAmplitude);
                    m_testSignalReadPos = 0;
                    std::cout << "Test signal enabled at runtime (type=" 
                              << guiState.testSignalTypeIdx << ", amp=" 
                              << guiState.testSignalAmplitude << ")\n";
                } else {
                    // Clear buffer so the audio callback falls back to capture device
                    m_testSignalData.clear();
                    m_testSignalReadPos = 0;
                    std::cout << "Test signal disabled at runtime\n";
                }
            }
            
            // Handle Spout name changes
            if (guiState.spoutNamesChanged) {                guiState.spoutNamesChanged = false;
                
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
                        m_diagnosticLog << "# AVA 10.3 Diagnostic Log\n";
                        m_diagnosticLog << "# Settings at start:\n";
                        m_diagnosticLog << "#   FFT Size: " << m_settings.getEffectiveFftSize() << "\n";
                        m_diagnosticLog << "#   Hop Size: " << m_settings.getEffectiveHopSize() << "\n";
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
                        m_diagnosticLog << "#   Audio Callback Thread: " << m_audioCallbackThreadId.load() << "\n";
                        m_diagnosticLog << "#   Processing Thread: " << m_processingThreadId.load() << "\n";
                        m_diagnosticLog << "#   Transport Thread: " << m_transportThreadId.load() << "\n";
                        m_diagnosticLog << "#   Transport Decoupled: true (separate thread from audio)\n";
                        m_diagnosticLog << "#   Hop Budget: " << (1000.0f * m_settings.getEffectiveHopSize() / (float)m_settings.sampleRate) << "ms\n";
                        m_diagnosticLog << "#\n";
                        
                        // Write data header
                        m_diagnosticLog << "timestamp_ms,input_peak_l,input_peak_r,input_db,input_clipped,"
                                        << "output_peak_l,output_peak_r,output_db,output_clipped,"
                                        << "dominant_freq_hz,dominant_hue,max_saturation,"
                                        << "fft_time_ms,encode_time_ms,transport_time_ms,multires_time_ms,multires_enabled,"
                                        << "pv_time_ms,"
                                        << "frames_sent,frames_recv,"
                                        << "sent_hue,sent_sat,recv_hue,recv_sat,"
                                        << "output_freq_hz,output_hue,audio_buffer_used,"
                                        << "diag_peak_before_fft,diag_raw_mag_max,diag_norm_mag_max,diag_max_sat,"
                                        << "fft_size,hop_size,image_width,image_height,bins_per_row,"
                                        << "min_freq,max_freq,min_db,max_db,"
                                        << "synth_freq_min,synth_freq_max,synth_min_db,synth_max_db,"
                                        << "log_freq,log_y_map,attack_smooth,release_smooth,"
                                        << "use_pv,use_multires,hybrid_blend,window_fn,low_latency,interp_frames,"
                                        << "underrun_count,overrun_count,input_ring_used,output_ring_used,"
                                        << "min_ring_avail,max_ring_avail,"
                                        << "warble_am,warble_fm,dominant_bin_mag_var,"
                                        << "headroom_warning,headroom_alert,cpu_load,"
                                        << "callback_duration_ms,output_ring_at_pull,"
                                        << "spout_sender_conn,transport_queue_depth,"
                                        << "pipeline_total_ms,bins_changed\n";
                        m_diagnosticLog.flush();
                        m_diagnosticLogActive = true;
                        m_lastLoggedBinsPerRow = m_encodingParams.binsPerRow;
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
                               << guiState.phaseVocoderTimeMs << ","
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
                               << guiState.diagMaxSaturation << ","
                               // Extended columns — static settings + runtime health
                               << m_settings.getEffectiveFftSize() << ","
                               << m_settings.getEffectiveHopSize() << ","
                               << m_settings.imageWidth << ","
                               << m_settings.imageHeight << ","
                               << m_encodingParams.binsPerRow << ","
                               << m_encodingParams.minFreq << ","
                               << m_encodingParams.maxFreq << ","
                               << m_encodingParams.minDb << ","
                               << m_encodingParams.maxDb << ","
                               << guiState.synthFreqMin << ","
                               << guiState.synthFreqMax << ","
                               << guiState.synthMinDb << ","
                               << guiState.synthMaxDb << ","
                               << (m_encodingParams.useLogFrequency ? 1 : 0) << ","
                               << (m_encodingParams.useLogYMapping ? 1 : 0) << ","
                               << m_encodingParams.attackSmoothing << ","
                               << m_encodingParams.releaseSmoothing << ","
                               << (guiState.usePhaseVocoder ? 1 : 0) << ","
                               << (guiState.useMultiResolution ? 1 : 0) << ","
                               << guiState.hybridBlendFactor << ","
                               << guiState.windowFunction << ","
                               << (guiState.lowLatencyMode ? 1 : 0) << ","
                               << (guiState.interpolateSpectralFrames ? 1 : 0) << ","
                               << m_outputUnderruns.load(std::memory_order_relaxed) << ","
                               << m_inputOverruns.load(std::memory_order_relaxed) << ","
                               << guiState.audioRingUsed << ","
                               << guiState.outputRingUsed << ","
                               << m_minRingAvail.load(std::memory_order_relaxed) << ","
                               << m_maxRingAvail.load(std::memory_order_relaxed) << ","
                               << guiState.warbleAM << ","
                               << guiState.warbleFM << ","
                               << guiState.dominantBinMagVar << ","
                               << guiState.headroomWarning << ","
                               << (guiState.headroomAlert ? 1 : 0) << ","
                               << guiState.cpuLoad << ","
                               // New diagnostic columns
                               << m_diagCallbackDurationMs.load(std::memory_order_relaxed) << ","
                               << m_diagOutputRingAtPull.load(std::memory_order_relaxed) << ","
                               << (m_spoutTransport && m_spoutTransport->isSenderConnected() ? 1 : 0) << ","
                               << m_diagTransportQueueDepth.load(std::memory_order_relaxed) << ","
                               << (guiState.fftTimeMs + guiState.encodeTimeMs + guiState.transportTimeMs + guiState.phaseVocoderTimeMs) << ",";
                {
                    int binsNow = m_encodingParams.binsPerRow;
                    m_diagnosticLog << ((binsNow != m_lastLoggedBinsPerRow) ? 1 : 0) << "\n";
                    m_lastLoggedBinsPerRow = binsNow;
                }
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
            guiState.encodeTimeMs       = m_diagEncodeTimeMs.load(std::memory_order_relaxed);
            guiState.transportTimeMs    = m_diagTransportTimeMs.load(std::memory_order_relaxed);
            guiState.multiResTimeMs     = m_diagMultiResTimeMs.load(std::memory_order_relaxed);
            guiState.multiResEnabled    = m_diagMultiResEnabled.load(std::memory_order_relaxed);
            guiState.phaseVocoderTimeMs = m_diagPhaseVocoderTimeMs.load(std::memory_order_relaxed);
            guiState.sentDominantHue = m_diagSentDominantHue.load(std::memory_order_relaxed);
            guiState.sentDominantSaturation = m_diagSentDominantSaturation.load(std::memory_order_relaxed);
            guiState.receivedDominantHue = m_diagReceivedDominantHue.load(std::memory_order_relaxed);
            guiState.receivedDominantSaturation = m_diagReceivedDominantSaturation.load(std::memory_order_relaxed);
            guiState.outputDominantFreq = m_diagOutputDominantFreq.load(std::memory_order_relaxed);
            guiState.outputDominantHue = m_diagOutputDominantHue.load(std::memory_order_relaxed);
            guiState.audioBufferUsed = m_diagAudioBufferUsed.load(std::memory_order_relaxed);
            guiState.warbleAM         = m_diagWarbleAM.load(std::memory_order_relaxed);
            guiState.warbleFM         = m_diagWarbleFM.load(std::memory_order_relaxed);
            guiState.dominantBinMagVar= m_diagDominantBinMagVar.load(std::memory_order_relaxed);
            // Ring buffer fill: audioRingUsed is sample-pairs (ring stores interleaved, /2)
            guiState.audioRingUsed     = static_cast<int>(m_inputRing.available() / 2);
            guiState.audioRingCapacity = static_cast<int>(m_inputRing.capacity() / 2);
            guiState.outputRingUsed    = static_cast<int>(m_outputRing.available() / 2);
            guiState.outputRingCapacity= static_cast<int>(m_outputRing.capacity() / 2);
            guiState.frameRate = m_settings.getFrameRate();
            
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
                int maxSearchLag = std::min(m_settings.getEffectiveFftSize() * 3, static_cast<int>(HISTORY_SIZE / 4));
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
        std::cout << "  \"fft_size\": " << m_settings.getEffectiveFftSize() << ",\n";
        std::cout << "  \"hop_size\": " << m_settings.getEffectiveHopSize() << ",\n";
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

    // Stop audio engine FIRST so no more callbacks push to recordRing
    if (m_audioEngine) {
        m_audioEngine->stop();
    }

    // Now signal writer thread to stop and let it drain remaining data
    m_writerShouldStop.store(true, std::memory_order_release);
    if (m_writerThread.joinable()) {
        m_writerThread.join();
    }

    // Stop transport thread
    m_transportShouldStop.store(true, std::memory_order_relaxed);
    m_transportSendCV.notify_all();  // Wake transport thread so it can exit
    if (m_transportThread.joinable()) {
        m_transportThread.join();
    }

    // Log record drops before closing writers
    uint64_t drops = m_recordDrops.load();
    if (drops > 0) {
        std::cout << "WARNING: " << drops << " recording frames dropped (ring overflow)\n";
    }

    // Close WAV writers after writer thread is fully stopped (no more data arriving)
    if (m_wavWriter) {
        m_wavWriter->close();
        m_wavWriter.reset();
    }
    if (m_inputWavWriter) {
        m_inputWavWriter->close();
        m_inputWavWriter.reset();
    }

    // Close logs after writer thread is fully stopped
    if (m_sampleLog.is_open()) {
        m_sampleLog.close();
        m_sampleLogActive = false;
    }

    if (m_diagnosticLogActive && m_diagnosticLog.is_open()) {
        m_diagnosticLog.close();
        m_diagnosticLogActive = false;
        std::cout << "Diagnostic logging stopped.\n";
    }
    
    if (m_processThread.joinable()) {
        m_processThread.join();
    }
    
    std::cout << "\nStopped.\n";
}

} // namespace avrt

