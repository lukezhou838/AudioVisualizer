#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Application.h"
#include <iostream>
#include <chrono>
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
    m_startTime = std::chrono::steady_clock::now();  // Record app start time for diagnostics
    
    std::cout << "\n=== AudioVisualizerRT ===\n";
    std::cout << "FFT Size: " << settings.fftSize << "\n";
    std::cout << "Hop Size: " << settings.hopSize << "\n";
    std::cout << "Image Size: " << settings.imageWidth << "x" << settings.imageHeight << "\n";
    std::cout << "Frame Rate: " << settings.getFrameRate() << " fps\n";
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
            
            // For loopback test, receiver listens to the ACTUAL sender name
            std::string actualReceiveName = settings.loopbackTest ? actualSenderName : receiveName;
            if (settings.loopbackTest) {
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
        if (!m_display->initialize(settings.imageWidth, settings.imageHeight, "AudioVisualizerRT")) {
            std::cerr << "Failed to initialize display (non-fatal)" << std::endl;
            m_display.reset();
        } else {
            m_display->setShowSendDisplay(settings.showSendDisplay);
            m_display->setShowReceiveDisplay(settings.showReceiveDisplay);
        }
    }
    
    // Initialize frames
    m_sendFrame.resize(settings.imageWidth, settings.imageHeight);
    m_receiveFrame.resize(settings.imageWidth, settings.imageHeight);
    
    // Initialize audio comparison history buffers
    m_inputHistory.resize(HISTORY_SIZE, 0.0f);
    m_outputHistory.resize(HISTORY_SIZE, 0.0f);
    m_historyWritePos = 0;
    
    // Set audio callback
    m_audioEngine->setCallback([this](const float* input, float* output, int numFrames) {
        audioCallback(input, output, numFrames);
    });
    
    return true;
}

void Application::audioCallback(const float* input, float* output, int numFrames) {
    m_totalCallbacks++;
    
    // Push input samples to ring buffer (interleaved stereo)
    for (int i = 0; i < numFrames * 2; ++i) {
        if (!m_inputRing.push(input[i])) {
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
    
    // Pop output samples from ring buffer
    for (int i = 0; i < numFrames * 2; ++i) {
        if (!m_outputRing.pop(output[i])) {
            output[i] = 0.0f;  // Silence if no data
            hadUnderrun = true;
            underrunCount++;
        }
    }
    
    if (hadUnderrun) {
        m_outputUnderruns++;
        m_consecutiveUnderruns++;
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_startTime).count();
        m_lastUnderrunTime.store(static_cast<uint64_t>(elapsed));
    } else {
        m_consecutiveUnderruns = 0;
    }
    
    // Store samples for quality comparison (mono mix of stereo)
    for (int i = 0; i < numFrames; ++i) {
        float inputMono = (input[i * 2] + input[i * 2 + 1]) * 0.5f;
        float outputMono = (output[i * 2] + output[i * 2 + 1]) * 0.5f;
        
        m_inputHistory[m_historyWritePos] = inputMono;
        m_outputHistory[m_historyWritePos] = outputMono;
        m_historyWritePos = (m_historyWritePos + 1) % HISTORY_SIZE;
    }
}

void Application::processingThread() {
    std::vector<float> leftIn(4096);
    std::vector<float> rightIn(4096);
    std::vector<float> leftOut(4096);
    std::vector<float> rightOut(4096);
    
    std::string receiveName = "AudioVisualizerRT_Return";
    
    while (!m_shouldStop) {
        auto frameStart = std::chrono::high_resolution_clock::now();
        
        // Collect samples from ring buffer
        int samplesAvailable = static_cast<int>(m_inputRing.available() / 2);
        int samplesToProcess = std::min(samplesAvailable, m_settings.hopSize);
        
        if (samplesToProcess > 0) {
            // Deinterleave
            for (int i = 0; i < samplesToProcess; ++i) {
                float l, r;
                m_inputRing.pop(l);
                m_inputRing.pop(r);
                leftIn[i] = l;
                rightIn[i] = r;
            }
            
            // Push to spectral processor
            m_spectralProcessor->pushSamples(leftIn.data(), rightIn.data(), samplesToProcess);
        }
        
        // Check if frame is ready
        if (m_spectralProcessor->isFrameReady()) {
            // Get spectral frame
            SpectralFrame spectralFrame = m_spectralProcessor->getFrame();
            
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
            
            // Encode to visual
            {
                std::lock_guard<std::mutex> lock(m_frameMutex);
                
                // Get current encoding params (protected by mutex in main thread)
                EncodingParams params;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    params = m_encodingParams;
                }
                
                HSVEncoder::encode(spectralFrame, m_sendFrame, 
                                   m_settings.imageWidth, m_settings.imageHeight, params);
                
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
            VisualFrame receivedFrame;
            bool received = false;
            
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
                
                // Set for synthesis
                m_spectralProcessor->setProcessedFrame(processedSpectral);
                
                m_transportStatus.framesReceived++;
                
                {
                    std::lock_guard<std::mutex> lock(m_frameMutex);
                    m_receiveFrame = receivedFrame;
                }
                m_newReceiveFrame = true;
            } else if (m_settings.internalLoopback) {
                // Internal loopback: encode -> decode without Spout (for codec quality testing)
                SpectralFrame processedSpectral;
                
                EncodingParams params;
                {
                    std::lock_guard<std::mutex> encLock(m_encodingMutex);
                    params = m_encodingParams;
                }
                
                // Use the visual frame we just encoded (m_sendFrame)
                HSVEncoder::decode(m_sendFrame, processedSpectral, 
                                   m_settings.fftSize, m_settings.sampleRate, params);
                
                m_spectralProcessor->setProcessedFrame(processedSpectral);
                m_transportStatus.framesReceived++;
                
                {
                    std::lock_guard<std::mutex> lock(m_frameMutex);
                    m_receiveFrame = m_sendFrame;  // Show encoded frame as "received"
                }
                m_newReceiveFrame = true;
            } else {
                // Passthrough - use original spectral data
                m_spectralProcessor->setProcessedFrame(spectralFrame);
            }
        }
        
        // Pop synthesized samples
        int available = m_spectralProcessor->popSamples(leftOut.data(), rightOut.data(), m_settings.hopSize);
        
        // DEBUG: Track output audio - print even when available is 0
        static int debugOutputCounter = 0;
        static float maxOutputSample = 0.0f;
        static uint64_t lastReportedUnderruns = 0;
        static uint64_t lastReportedOverruns = 0;
        
        for (int i = 0; i < available; ++i) {
            float maxLR = std::max(std::abs(leftOut[i]), std::abs(rightOut[i]));
            if (maxLR > maxOutputSample) maxOutputSample = maxLR;
        }
        
        // Print comprehensive audio diagnostics periodically
        if (++debugOutputCounter % 1000 == 0) {  // Every ~2 seconds at 46.9fps
            uint64_t currentUnderruns = m_outputUnderruns.load();
            uint64_t currentOverruns = m_inputOverruns.load();
            uint64_t totalCallbacks = m_totalCallbacks.load();
            int minRing = m_minRingAvail.load();
            int maxRing = m_maxRingAvail.load();
            int currentRing = static_cast<int>(m_outputRing.available());
            uint64_t lastUnderrunMs = m_lastUnderrunTime.load();
            uint64_t consecutiveUnderruns = m_consecutiveUnderruns.load();
            
            // Calculate underrun rate
            double underrunRate = totalCallbacks > 0 ? 
                (100.0 * currentUnderruns / totalCallbacks) : 0.0;
            
            std::cout << "\n=== AUDIO DIAGNOSTICS ===\n";
            std::cout << "Ring Buffer: current=" << currentRing 
                      << ", min=" << minRing << ", max=" << maxRing << " samples\n";
            std::cout << "Underruns: " << currentUnderruns 
                      << " (+" << (currentUnderruns - lastReportedUnderruns) << " since last)"
                      << ", rate=" << std::fixed << std::setprecision(2) << underrunRate << "%\n";
            std::cout << "Overruns (input): " << currentOverruns 
                      << " (+" << (currentOverruns - lastReportedOverruns) << " since last)\n";
            std::cout << "Total callbacks: " << totalCallbacks << "\n";
            
            if (currentUnderruns > 0) {
                std::cout << "Last underrun: " << lastUnderrunMs << "ms since start";
                if (consecutiveUnderruns > 0) {
                    std::cout << " (ACTIVE: " << consecutiveUnderruns << " consecutive!)";
                }
                std::cout << "\n";
            }
            
            // Health status
            std::cout << "Status: ";
            if (underrunRate == 0 && currentOverruns == 0) {
                std::cout << "✓ HEALTHY\n";
            } else if (underrunRate < 1.0) {
                std::cout << "⚠ MINOR DROPOUTS\n";
            } else if (underrunRate < 5.0) {
                std::cout << "⚠ MODERATE DROPOUTS - consider increasing buffer\n";
            } else {
                std::cout << "✗ SEVERE DROPOUTS - buffer too small or CPU overloaded\n";
            }
            std::cout << "========================\n\n";
            
            lastReportedUnderruns = currentUnderruns;
            lastReportedOverruns = currentOverruns;
            
            // Reset min/max for next period
            m_minRingAvail.store(65536);
            m_maxRingAvail.store(0);
            
            maxOutputSample = 0.0f;
        }
        
        // Push to output ring buffer (interleaved)
        for (int i = 0; i < available; ++i) {
            m_outputRing.push(leftOut[i]);
            m_outputRing.push(rightOut[i]);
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
    
    // Start processing thread
    m_processThread = std::thread(&Application::processingThread, this);
    
    // Start audio
    m_audioEngine->start();
    
    std::cout << "Running... Press Ctrl+C to stop\n\n";
    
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
        // Update display
        if (m_display) {
            if (m_display->shouldClose()) {
                m_shouldStop = true;
                break;
            }
            
            // Handle audio device changes from GUI
            GUIState& guiState = m_display->getGUIState();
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
                        m_spectralProcessor = std::make_unique<SpectralProcessor>();
                        if (!m_spectralProcessor->initialize(m_settings.fftSize, m_settings.hopSize,
                                                              m_settings.sampleRate,
                                                              static_cast<WindowFunction>(m_settings.windowFunction))) {
                            std::cerr << "Failed to reinitialize spectral processor!\n";
                        } else {
                            std::cout << "SpectralProcessor reinitialized: FFT=" << m_settings.fftSize 
                                      << " Hop=" << m_settings.hopSize << " SR=" << m_settings.sampleRate << "\n";
                        }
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
                
                // Reinitialize spectral processor with new parameters
                m_spectralProcessor = std::make_unique<SpectralProcessor>();
                if (!m_spectralProcessor->initialize(m_settings.fftSize, m_settings.hopSize,
                                                      m_settings.sampleRate,
                                                      static_cast<WindowFunction>(m_settings.windowFunction))) {
                    std::cerr << "Failed to reinitialize spectral processor!\n";
                } else {
                    std::cout << "SpectralProcessor reinitialized successfully\n";
                }
                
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
            }
            
            // Update input levels from audio engine
            m_display->updateInputLevels(m_audioEngine->getInputPeak(), m_audioEngine->getInputPeak());
            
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
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(16));  // ~60fps
    }
    
    stop();
}

void Application::stop() {
    m_shouldStop = true;
    m_running = false;
    
    if (m_processThread.joinable()) {
        m_processThread.join();
    }
    
    if (m_audioEngine) {
        m_audioEngine->stop();
    }
    
    std::cout << "\nStopped.\n";
}

} // namespace avrt
