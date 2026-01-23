#pragma once

#include <cstdint>
#include <vector>
#include <complex>
#include <string>

namespace avrt {

// Audio sample type (32-bit float)
using Sample = float;

// Complex type for FFT
using Complex = std::complex<float>;

// Spectral bin data
struct SpectralBin {
    float magnitude;    // Amplitude (linear)
    float phase;        // Phase in radians [-π, π]
    float frequency;    // Frequency in Hz
};

// Single spectral frame (one FFT window)
struct SpectralFrame {
    std::vector<SpectralBin> leftBins;
    std::vector<SpectralBin> rightBins;
    int fftSize;
    int sampleRate;
    double timestamp;   // Time in seconds from start
};

// Visual frame (image data for TD)
struct VisualFrame {
    std::vector<float> pixels;  // RGBA float32 interleaved
    int width;
    int height;
    double timestamp;
    
    void resize(int w, int h) {
        width = w;
        height = h;
        pixels.resize(static_cast<size_t>(w) * h * 4, 0.0f);
    }
    
    size_t byteSize() const {
        return pixels.size() * sizeof(float);
    }
};

// Audio device info
struct AudioDeviceInfo {
    int id;
    std::string name;
    int maxInputChannels;
    int maxOutputChannels;
    int defaultSampleRate;
    bool isDefault;
};

// Processing settings
// OPTIMAL DEFAULTS for lossless audio-visual-audio at 48kHz:
// FFT=4096 gives 2049 bins with 11.7Hz frequency resolution
// Hop=1024 gives 46.875 fps visual frame rate (close to 60fps in TD)
// Image=512x512 fits 2049 bins with binsPerRow=8 (needs 257 rows)
// Window=Hann (0) is ideal for spectral analysis
struct ProcessingSettings {
    int fftSize = 4096;          // 2049 frequency bins
    int hopSize = 1024;          // 46.875 fps at 48kHz
    int imageWidth = 512;        // Must be divisible by binsPerRow (512/8=64 ✓)
    int imageHeight = 512;       // Must be >= ceil(2049/8) = 257 rows
    int sampleRate = 48000;      // Standard audio sample rate
    
    // Window function: 0=Hann, 1=Hamming, 2=Blackman, 3=Kaiser
    // Hann is recommended for spectral analysis (good frequency resolution)
    int windowFunction = 0;
    
    // Transport: 0=SharedMemory, 1=Spout, 2=Both
    int transportMode = 2;
    
    // Display toggles
    bool showSendDisplay = true;
    bool showReceiveDisplay = true;
    
    // Loopback test mode - receiver listens to own sender
    bool loopbackTest = false;
    
    // Internal loopback - encode->decode without Spout (for codec testing)
    bool internalLoopback = true;  // Default ON for quality testing
    
    int getNumBins() const { return fftSize / 2 + 1; }
    float getFrameRate() const { return static_cast<float>(sampleRate) / hopSize; }
    
    // Calculate minimum image height needed
    int getRequiredImageHeight(int binsPerRow = 8) const {
        return (getNumBins() + binsPerRow - 1) / binsPerRow;
    }
};

// Transport status
struct TransportStatus {
    bool sharedMemConnected = false;
    bool spoutSendConnected = false;
    bool spoutReceiveConnected = false;
    uint64_t framesSent = 0;
    uint64_t framesReceived = 0;
    double lastSendTime = 0;
    double lastReceiveTime = 0;
};

// Audio Quality Metrics - for comparing input vs output
struct AudioQualityMetrics {
    float inputRms = 0.0f;          // RMS level of input audio
    float outputRms = 0.0f;         // RMS level of reconstructed output
    float rmsError = 0.0f;          // RMS of difference between input and output
    float snrDb = 0.0f;             // Signal-to-noise ratio in dB
    float correlation = 0.0f;       // Cross-correlation coefficient (-1 to 1)
    float spectralError = 0.0f;     // Average spectral magnitude error
    uint64_t samplesCompared = 0;   // Number of samples compared
    float peakError = 0.0f;         // Maximum absolute difference
    float detectedLatencyMs = 0.0f; // Auto-detected latency in milliseconds
    int detectedLatencySamples = 0; // Auto-detected latency in samples
};

// Performance metrics
struct PerformanceMetrics {
    double audioLatencyMs = 0;
    double fftTimeMs = 0;
    double encodeTimeMs = 0;
    double transportTimeMs = 0;
    double totalLatencyMs = 0;
    float cpuUsage = 0;
    float gpuUsage = 0;
    int droppedFrames = 0;
};

} // namespace avrt
