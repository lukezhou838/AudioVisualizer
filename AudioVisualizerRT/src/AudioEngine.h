#pragma once

#include "Types.h"
#include "RingBuffer.h"
#include <vector>
#include <string>
#include <functional>
#include <thread>
#include <atomic>
#include <memory>

// Forward declarations for WASAPI
struct IMMDeviceEnumerator;
struct IMMDevice;
struct IAudioClient;
struct IAudioCaptureClient;
struct IAudioRenderClient;

namespace avrt {

// Callback for audio data
using AudioCallback = std::function<void(const float* input, float* output, int numFrames)>;

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();
    
    // Device enumeration
    std::vector<AudioDeviceInfo> getInputDevices();
    std::vector<AudioDeviceInfo> getOutputDevices();
    
    // Initialize with specific devices
    bool initialize(int inputDeviceId, int outputDeviceId, int sampleRate, int bufferSize);
    void shutdown();
    
    // Start/stop audio processing
    bool start();
    void stop();
    bool isRunning() const { return m_running; }
    
    // Set audio callback
    void setCallback(AudioCallback callback) { m_callback = callback; }
    
    // Get settings
    int getSampleRate() const { return m_sampleRate; }
    int getBufferSize() const { return m_bufferSize; }
    int getInputChannels() const { return m_inputChannels; }
    int getOutputChannels() const { return m_outputChannels; }
    
    // Performance / diagnostics
    double getLatencyMs() const;
    float getCpuLoad() const { return m_cpuLoad; }
    uint64_t getSamplesReceived() const { return m_samplesReceived; }
    float getInputPeak() const { return m_inputPeak; }

private:
    void audioThread();
    bool initializeWASAPI(int inputDeviceId, int outputDeviceId);
    void cleanupWASAPI();
    
    // WASAPI interfaces
    IMMDeviceEnumerator* m_deviceEnumerator = nullptr;
    IMMDevice* m_inputDevice = nullptr;
    IMMDevice* m_outputDevice = nullptr;
    IAudioClient* m_inputClient = nullptr;
    IAudioClient* m_outputClient = nullptr;
    IAudioCaptureClient* m_captureClient = nullptr;
    IAudioRenderClient* m_renderClient = nullptr;
    
    // Thread management
    std::thread m_audioThread;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_shouldStop{false};
    
    // Audio settings
    int m_sampleRate = 44100;
    int m_bufferSize = 512;
    int m_inputChannels = 2;
    int m_outputChannels = 2;
    
    // Callback
    AudioCallback m_callback;
    
    // Performance monitoring
    std::atomic<float> m_cpuLoad{0.0f};
    std::atomic<uint64_t> m_samplesReceived{0};
    std::atomic<float> m_inputPeak{0.0f};
    
    // WASAPI-level diagnostics (closest to hardware)
    std::atomic<uint64_t> m_wasapiDroppedFrames{0};     // Frames we couldn't write to WASAPI
    std::atomic<uint64_t> m_wasapiGetBufferFails{0};    // GetBuffer() failures
    std::atomic<uint64_t> m_wasapiWriteCount{0};        // Successful writes
    std::atomic<uint64_t> m_clippedSamples{0};          // Samples > 1.0 or < -1.0
    std::atomic<uint64_t> m_nanSamples{0};              // NaN or Inf samples detected
    std::atomic<float> m_outputPeak{0.0f};              // Peak output level
    std::atomic<int> m_minWasapiAvailable{99999};       // Min WASAPI buffer space
    std::atomic<int> m_maxWasapiPadding{0};             // Max WASAPI buffer padding
    
    // Temporary buffers
    std::vector<float> m_inputBuffer;
    std::vector<float> m_outputBuffer;
};

} // namespace avrt
