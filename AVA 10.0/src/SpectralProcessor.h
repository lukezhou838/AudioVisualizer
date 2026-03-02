#pragma once

#include "Types.h"
#include <vector>
#include <memory>
#include <cuda_runtime.h>
#include <cufft.h>

namespace avrt {

// Window function types
enum class WindowFunction {
    Hann = 0,
    Hamming = 1,
    Blackman = 2,
    Kaiser = 3
};

class SpectralProcessor {
public:
    SpectralProcessor();
    ~SpectralProcessor();
    
    // Initialize with FFT parameters
    bool initialize(int fftSize, int hopSize, int sampleRate, WindowFunction windowFunc = WindowFunction::Hann);
    void shutdown();
    
    // Push stereo samples for analysis
    void pushSamples(const float* left, const float* right, int numSamples);
    
    // Check if a frame is ready
    bool isFrameReady() const;
    
    // Get the current spectral frame (analysis)
    SpectralFrame getFrame();
    
    // Set processed frame for synthesis (from TD)
    void setProcessedFrame(const SpectralFrame& frame);
    
    // Pop reconstructed samples
    int popSamples(float* left, float* right, int maxSamples);
    
    // Get settings
    int getFFTSize() const { return m_fftSize; }
    int getHopSize() const { return m_hopSize; }
    int getNumBins() const { return m_fftSize / 2 + 1; }
    float getFrameRate() const { return static_cast<float>(m_sampleRate) / m_hopSize; }
    
    // How many more samples needed before next frame is ready
    // Returns 0 if a frame is already ready (call getFrame first)
    int samplesNeeded() const { return m_frameReady ? 0 : (m_fftSize - m_samplesAccumulated); }
    
    // Output limiter settings
    void setLimiterMode(int mode) { m_limiterMode = mode; }
    void setLimiterThreshold(float threshold) { m_limiterThreshold = threshold; }
    int getLimiterMode() const { return m_limiterMode; }
    float getLimiterThreshold() const { return m_limiterThreshold; }
    
    // Performance metrics
    double getLastFFTTimeMs() const { return m_lastFFTTimeMs; }

private:
    // Generate window function
    void generateWindow(WindowFunction func);
    
    // CUDA FFT operations
    void performForwardFFT();
    void performInverseFFT();
    
    // FFT parameters
    int m_fftSize = 4096;
    int m_hopSize = 1024;
    int m_sampleRate = 44100;
    int m_numBins;
    
    // Window function
    std::vector<float> m_window;
    std::vector<float> m_synthesisWindow;
    
    // Input accumulation buffers (CPU)
    std::vector<float> m_inputLeftBuffer;
    std::vector<float> m_inputRightBuffer;
    int m_inputWritePos = 0;
    int m_samplesAccumulated = 0;
    
    // Output overlap-add buffers (CPU)
    std::vector<float> m_outputLeftBuffer;
    std::vector<float> m_outputRightBuffer;
    int m_outputWritePos = 0;   // Monotonic write position for overlap-add
    int m_outputReadPos = 0;
    int m_outputAvailable = 0;
    int64_t m_totalSamplesWritten = 0;  // Total samples added via overlap-add
    
    // GPU buffers
    float* d_inputLeft = nullptr;
    float* d_inputRight = nullptr;
    float* d_outputLeft = nullptr;
    float* d_outputRight = nullptr;
    float* d_window = nullptr;
    cufftComplex* d_spectrumLeft = nullptr;
    cufftComplex* d_spectrumRight = nullptr;
    
    // cuFFT plans
    cufftHandle m_forwardPlan;
    cufftHandle m_inversePlan;
    bool m_planCreated = false;
    
    // Current spectral frame
    SpectralFrame m_currentFrame;
    SpectralFrame m_processedFrame;
    bool m_frameReady = false;
    bool m_processedFrameAvailable = false;
    
    // Performance
    double m_lastFFTTimeMs = 0;
    
    // Output limiter
    int m_limiterMode = 1;           // LimiterMode::SoftClip
    float m_limiterThreshold = 0.8f; // Compression onset threshold
    float m_lookaheadGain = 1.0f;    // State for lookahead limiter
    
    // CUDA stream
    cudaStream_t m_stream;
};

// CUDA kernel declarations (implemented in .cu file)
extern "C" {
    void applyWindowKernel(float* signal, const float* window, int size, cudaStream_t stream);
    void overlapAddKernel(float* output, const float* input, const float* window, 
                          int fftSize, int hopSize, int outputOffset, cudaStream_t stream);
    void extractMagnitudePhaseKernel(const cufftComplex* spectrum, float* magnitude, 
                                      float* phase, int numBins, cudaStream_t stream);
    void applyMagnitudePhaseKernel(cufftComplex* spectrum, const float* magnitude,
                                    const float* phase, int numBins, cudaStream_t stream);
}

} // namespace avrt
