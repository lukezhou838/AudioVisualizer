#pragma once

#include "Types.h"
#include "AudioEngine.h"
#include "SpectralProcessor.h"
#include "HSVEncoder.h"
#include "SharedMemoryTransport.h"
#include "SpoutTransport.h"
#include "VisualDisplay.h"
#include <memory>
#include <atomic>
#include <thread>
#include <mutex>

namespace avrt {

class Application {
public:
    Application();
    ~Application();
    
    // Initialize the application
    bool initialize(const ProcessingSettings& settings, 
                    int inputDeviceId, int outputDeviceId,
                    const std::string& sendName, const std::string& receiveName);
    
    // Main run loop
    void run();
    
    // Stop the application
    void stop();
    
    // Get performance metrics
    const PerformanceMetrics& getMetrics() const { return m_metrics; }
    const TransportStatus& getTransportStatus() const { return m_transportStatus; }

private:
    // Audio callback (called from audio thread)
    void audioCallback(const float* input, float* output, int numFrames);
    
    // Processing thread
    void processingThread();
    
    // Components
    std::unique_ptr<AudioEngine> m_audioEngine;
    std::unique_ptr<SpectralProcessor> m_spectralProcessor;
    std::unique_ptr<SharedMemoryTransport> m_sharedMemSender;
    std::unique_ptr<SharedMemoryTransport> m_sharedMemReceiver;
    std::unique_ptr<SpoutTransport> m_spoutTransport;
    std::unique_ptr<VisualDisplay> m_display;
    
    // Settings
    ProcessingSettings m_settings;
    EncodingParams m_encodingParams;  // Encoding parameters from GUI
    std::mutex m_encodingMutex;       // Protects m_encodingParams
    
    // State
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_shouldStop{false};
    
    // Processing thread
    std::thread m_processThread;
    std::mutex m_frameMutex;
    
    // Current frames
    VisualFrame m_sendFrame;
    VisualFrame m_receiveFrame;
    std::atomic<bool> m_newSendFrame{false};
    std::atomic<bool> m_newReceiveFrame{false};
    
    // Metrics
    PerformanceMetrics m_metrics;
    TransportStatus m_transportStatus;
    AudioQualityMetrics m_qualityMetrics;  // Input vs Output comparison
    
    // Ring buffers for audio (sample interleaved)
    RingBuffer<float> m_inputRing{65536};
    RingBuffer<float> m_outputRing{65536};
    
    // Audio comparison buffers (for measuring quality)
    std::vector<float> m_inputHistory;     // Recent input samples for comparison
    std::vector<float> m_outputHistory;    // Recent output samples for comparison
    size_t m_historyWritePos = 0;
    static constexpr size_t HISTORY_SIZE = 48000;  // 1 second at 48kHz
    
    // Dropout/underrun tracking
    std::atomic<uint64_t> m_outputUnderruns{0};      // Output buffer ran empty
    std::atomic<uint64_t> m_inputOverruns{0};        // Input buffer overflow (too slow)
    std::atomic<uint64_t> m_totalCallbacks{0};       // Total audio callbacks
    std::atomic<int> m_minRingAvail{65536};          // Min ring buffer level seen
    std::atomic<int> m_maxRingAvail{0};              // Max ring buffer level seen
    std::atomic<uint64_t> m_lastUnderrunTime{0};     // Timestamp of last underrun (ms since start)
    std::atomic<uint64_t> m_consecutiveUnderruns{0}; // Consecutive underrun callbacks
    std::chrono::steady_clock::time_point m_startTime; // Application start time
};

} // namespace avrt
