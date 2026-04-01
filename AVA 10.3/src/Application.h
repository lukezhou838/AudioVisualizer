#pragma once

#include "Types.h"
#include "AudioEngine.h"
#include "SpectralProcessor.h"
#include "MultiResolutionFFT.h"
#include "PhaseVocoder.h"
#include "HSVEncoder.h"
#include "SharedMemoryTransport.h"
#include "SpoutTransport.h"
#include "VisualDisplay.h"
#include "WavWriter.h"
#include "AudioFilePlayer.h"
#include "testing/TestSignalGenerator.h"
#include <memory>
#include <atomic>
#include <thread>
#include <mutex>
#include <deque>
#include <condition_variable>

namespace avrt {

class Application {
public:
    Application();
    ~Application();
    
    // Initialize the application
    bool initialize(const ProcessingSettings& settings, 
                    int inputDeviceId, int outputDeviceId,
                    const std::string& sendName, const std::string& receiveName,
                    const std::string& shmemSendName, const std::string& shmemReceiveName);
    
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
    void writerThread();
    
    // Components
    std::unique_ptr<AudioEngine> m_audioEngine;
    std::unique_ptr<SpectralProcessor> m_spectralProcessor;
    std::unique_ptr<MultiResolutionFFT> m_multiResFFT;
    std::unique_ptr<PhaseVocoder> m_phaseVocoderL;
    std::unique_ptr<PhaseVocoder> m_phaseVocoderR;
    std::unique_ptr<SharedMemoryTransport> m_sharedMemSender;
    std::unique_ptr<SharedMemoryTransport> m_sharedMemReceiver;
    std::unique_ptr<SpoutTransport> m_spoutTransport;
    std::unique_ptr<VisualDisplay> m_display;
    
    // Multi-resolution and phase vocoder state
    bool m_useMultiResolution = true;      // Use MultiResolutionFFT for better visualization
    bool m_usePhaseVocoder = false;        // Phase vocoder OFF by default (can cause warble)
    
    // Settings
    ProcessingSettings m_settings;
    EncodingParams m_encodingParams;  // Encoding parameters from GUI
    EncodingParams m_decodeParams;    // Decode/synthesis parameters — independent freq+amp ranges
    std::mutex m_encodingMutex;       // Protects m_encodingParams
    
    // State
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_shouldStop{false};
    
    // SpectralProcessor synchronization (prevents race condition during parameter changes)
    std::atomic<bool> m_pauseProcessing{false};    // Signal processing thread to pause
    std::atomic<bool> m_processingActive{false};   // Processing thread reports activity
    
    // Processing thread
    std::thread m_processThread;
    std::thread m_writerThread;
    std::mutex m_frameMutex;
    std::atomic<bool> m_writerShouldStop{false};
    
    // Transport thread (decoupled from audio processing loop)
    std::thread m_transportThread;
    std::atomic<bool> m_transportShouldStop{false};
    // Send queue: processing thread pushes encoded frames; transport thread pops + sends
    std::deque<VisualFrame> m_transportSendQueue;
    std::mutex  m_transportSendMutex;
    std::condition_variable m_transportSendCV;
    // Receive queue: transport thread pushes frames from TD; processing thread pops for decode
    std::deque<VisualFrame> m_transportRecvQueue;
    std::mutex  m_transportRecvMutex;
    std::condition_variable m_transportRecvCV;
    static constexpr int k_transportQueueMax = 8;  // max queued frames before dropping oldest
    std::string m_shmemRecvName;  // SharedMem receiver name for transport thread
    void transportThread();
    // Whether the transport thread is running and ready
    std::atomic<bool> m_transportReady{false};
    
    // Current frames
    VisualFrame m_sendFrame;
    VisualFrame m_receiveFrame;
    std::atomic<bool> m_newSendFrame{false};
    std::atomic<bool> m_newReceiveFrame{false};

    // TD frame tracking
    bool m_hasReceivedSpectral = false;
    
    // Last output sample per channel (for fade-out on ring underrun instead of hard zero)
    float m_lastOutputSample[2] = {0.0f, 0.0f};
    
    // Metrics
    PerformanceMetrics m_metrics;
    TransportStatus m_transportStatus;
    AudioQualityMetrics m_qualityMetrics;  // Input vs Output comparison
    
    // Ring buffers for audio (sample interleaved)
    RingBuffer<float> m_inputRing{65536};
    RingBuffer<float> m_outputRing{65536};
    RingBuffer<float> m_recordRing{1048576};
    
    // Audio comparison buffers (for measuring quality)
    std::vector<float> m_inputHistory;     // Recent input samples for comparison
    std::vector<float> m_outputHistory;    // Recent output samples for comparison
    size_t m_historyWritePos = 0;
    static constexpr size_t HISTORY_SIZE = 48000;  // 1 second at 48kHz
    
    // Dropout/underrun tracking
    std::atomic<uint64_t> m_outputUnderruns{0};      // Output buffer ran empty
    std::atomic<uint64_t> m_inputOverruns{0};        // Input buffer overflow (too slow)
    std::atomic<uint64_t> m_recordDrops{0};          // Record ring full — frames dropped
    std::atomic<uint64_t> m_totalCallbacks{0};       // Total audio callbacks
    std::atomic<int> m_minRingAvail{65536};          // Min ring buffer level seen
    std::atomic<int> m_maxRingAvail{0};              // Max ring buffer level seen
    std::atomic<uint64_t> m_lastUnderrunTime{0};     // Timestamp of last underrun (ms since start)
    std::atomic<uint64_t> m_consecutiveUnderruns{0}; // Consecutive underrun callbacks
    std::chrono::steady_clock::time_point m_startTime; // Application start time
    
    // Startup grace period tracking - underruns during startup are expected due to
    // pipeline initialization delay and are tracked separately to avoid confusion
    std::atomic<uint64_t> m_startupUnderruns{0};     // Underruns during startup grace period
    std::atomic<bool> m_inStartupGracePeriod{true};  // Whether we're in the startup grace period
    static constexpr int STARTUP_GRACE_PERIOD_MS = 500;  // Minimum grace period (actual grace extends until first TD frame)
    static constexpr int RING_BUFFER_PREFILL_SAMPLES = 8192;  // Samples to pre-fill with silence
    
    // Audio gain/bypass (atomic for thread-safe audio callback access)
    std::atomic<float> m_inputGain{1.0f};
    std::atomic<float> m_outputGain{1.0f};
    std::atomic<bool> m_bypassProcessing{false};
    bool m_signalPassthrough = false;  // Test signal → output directly (no pipeline)
    
    // Smoothed magnitudes for attack/release envelope
    std::vector<float> m_smoothedLeftMags;
    std::vector<float> m_smoothedRightMags;
    
    // Diagnostic values (atomic for thread-safe access from processing thread)
    std::atomic<float> m_diagInputPeakBeforeFFT{0.0f};
    std::atomic<float> m_diagRawMagnitudeMax{0.0f};
    std::atomic<float> m_diagNormalizedMagnitudeMax{0.0f};
    std::atomic<float> m_diagMaxSaturation{0.0f};
    std::atomic<float> m_diagDominantFreq{0.0f};
    std::atomic<float> m_diagDominantHue{0.0f};
    std::atomic<float> m_diagOutputPeakL{0.0f};
    std::atomic<float> m_diagOutputPeakR{0.0f};
    std::atomic<bool> m_diagInputClipped{false};
    std::atomic<bool> m_diagOutputClipped{false};
    
    // Timing metrics (atomic for thread-safe access)
    std::atomic<float> m_diagEncodeTimeMs{0.0f};
    std::atomic<float> m_diagTransportTimeMs{0.0f};
    std::atomic<float> m_diagMultiResTimeMs{0.0f};
    std::atomic<float> m_diagPhaseVocoderTimeMs{0.0f};
    std::atomic<bool> m_diagMultiResEnabled{false};
    
    // Spout HSV metrics
    std::atomic<float> m_diagSentDominantHue{0.0f};
    std::atomic<float> m_diagSentDominantSaturation{0.0f};
    std::atomic<float> m_diagReceivedDominantHue{0.0f};
    std::atomic<float> m_diagReceivedDominantSaturation{0.0f};
    
    // Output frequency analysis
    std::atomic<float> m_diagOutputDominantFreq{0.0f};
    std::atomic<float> m_diagOutputDominantHue{0.0f};
    
    // Warble detection metrics (amplitude/frequency modulation artifacts)
    std::atomic<float> m_diagWarbleAM{0.0f};        // Amplitude modulation index (0=none, 1=severe)
    std::atomic<float> m_diagWarbleFM{0.0f};        // Frequency modulation index (0=none, 1=severe)
    std::atomic<float> m_diagDominantBinMagVar{0.0f};  // Magnitude variance of dominant bin
    
    // Buffer levels
    std::atomic<int> m_diagAudioBufferUsed{0};
    
    // TD Clipping Prevention
    std::atomic<float> m_diagHeadroomWarning{0.0f};
    std::atomic<bool> m_diagHeadroomAlert{false};

    // New diagnostics for enhanced logging
    std::atomic<float>    m_diagCallbackDurationMs{0.0f};   // Audio callback wall-clock duration
    std::atomic<int>      m_diagOutputRingAtPull{0};         // Output ring level (sample-pairs) at audio-card pull time
    std::atomic<int>      m_diagTransportQueueDepth{0};      // Frames queued awaiting Spout send
    // Thread identities — hashed std::thread::id stored as uint64_t, set once per thread
    std::atomic<uint64_t> m_audioCallbackThreadId{0};
    std::atomic<uint64_t> m_processingThreadId{0};
    std::atomic<uint64_t> m_transportThreadId{0};
    
    // Burst Metric Collection
    std::atomic<int> m_burstFrameCounter{0};
    std::atomic<bool> m_burstActive{false};
    
    // WAV recording
    std::unique_ptr<WavWriter> m_wavWriter;       // Records output (sonified) audio
    std::unique_ptr<WavWriter> m_inputWavWriter;  // Records input (before encoding) audio
    
    // Dynamic diagnostic logging (GUI-controlled)
    std::ofstream m_diagnosticLog;
    bool m_diagnosticLogActive = false;
    int  m_lastLoggedBinsPerRow = -1;    // Tracks previous binsPerRow for bins_changed column
    
    // Spectral data logging (detailed per-frame)
    std::ofstream m_spectralLog;
    bool m_spectralLogActive = false;
    bool m_logAllBins = false;  // Log all bins vs sampling
    
    // Sample-level audio logging
    std::ofstream m_sampleLog;
    bool m_sampleLogActive = false;
    uint64_t m_sampleLogCounter = 0;  // Sample counter for log
    
    // Test signal injection
    std::unique_ptr<TestSignalGenerator> m_testSignalGen;
    std::vector<float> m_testSignalData;
    size_t m_testSignalReadPos = 0;
    bool m_useTestSignal = false;
    
    // Audio file playback
    AudioFilePlayer m_audioFilePlayer;
    bool m_useAudioFile = false;   // mirrors GUIState::useAudioFile

    // Pre-allocated passthrough buffers — avoids heap allocation on the
    // TIME_CRITICAL audio callback thread (prevents priority inversion
    // with the Windows heap lock).  Sized in initialize().
    std::vector<float> m_ptBufL;
    std::vector<float> m_ptBufR;
};

} // namespace avrt
