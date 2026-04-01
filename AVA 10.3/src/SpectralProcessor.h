#pragma once

#include "Types.h"
#include "HSVEncoder.h"
#include <vector>
#include <memory>
#include <chrono>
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
    
    // Set processed frame for synthesis (from TD via CPU path)
    void setProcessedFrame(const SpectralFrame& frame);

    // Repeat the last overlap-add output (hold previous frame instead of injecting silence).
    // Call this when no new visual frame was received from TD to keep the audio flowing
    // with the most recent spectral content rather than inserting a silent hop.
    void repeatLastFrame();

    // GPU decode path: scatter-reduce pixel kernel → finalize → IFFT → overlap-add.
    // inputArray: CUDA array obtained from SpoutTransport::receiveFrameGpu() (D3D11/CUDA interop).
    // Caller must keep the CUDA resource mapped until this method returns.
    bool decodeVisualAndSetFrame(cudaArray_t inputArray, int width, int height,
                                 const EncodingParams& params);

    // GPU decode path using CPU-side pixel data (e.g. from SharedMemory transport).
    // Performs an H2D upload then runs the same GPU scatter/finalize/IFFT/OLA pipeline.
    bool decodeVisualAndSetFrame(const float* cpuPixelsRGBA, int width, int height,
                                 const EncodingParams& params);
    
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

    // Overlap-add helper shared by setProcessedFrame() and decodeVisualAndSetFrame()
    // outputLeft/Right must hold m_fftSize samples already normalized by 1/m_fftSize.
    void performOverlapAdd(const float* outputLeft, const float* outputRight);

    // Internal: scatter+finalize+IFFT+OLA using an already-created texture object.
    // Both decodeVisualAndSetFrame() overloads delegate to this.
    bool decodeFromTexture(cudaTextureObject_t texObj, int width, int height,
                           const EncodingParams& params);
    
    // FFT parameters
    int m_fftSize = 4096;
    int m_hopSize = 1024;
    int m_sampleRate = 48000;
    int m_numBins;
    
    // Window function
    std::vector<float> m_window;
    std::vector<float> m_synthesisWindow;
    float m_olaCorrectionFactor = 0.75f;
    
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

    // Last overlap-add input (for repeatLastFrame hold behavior)
    std::vector<float> m_lastOlaLeft;
    std::vector<float> m_lastOlaRight;
    bool m_hasLastOla = false;

    // State for GPU re-synthesis in repeatLastFrame()
    bool m_hasDecodedFrame = false;
    float m_lastMinDb = -120.0f;
    float m_lastMaxDb = 0.0f;
    int m_lastIsExternalSource = 0;
    
    // V5 Refactor parameters for repeatLastFrame
    float m_lastLogMin = 0.0f;
    float m_lastLogRange = 1.0f;
    float m_lastSafeMinFreq = 0.0f;
    float m_lastLinRange = 1.0f;
    int   m_lastUseLogFrequency = 0;
    float m_lastInvWidthM1 = 1.0f;
    float m_lastInvMaxEncodeHue = 1.0f;

    // OLA diagnostics (periodic logging)
    int m_diagOlaFrameCount = 0;
    int m_diagOlaDropCount = 0;
    int m_diagPopCount = 0;
    int m_diagPopSamples = 0;
    float m_diagOlaPeakMax = 0.0f;
    std::chrono::steady_clock::time_point m_diagOlaLastReport = std::chrono::steady_clock::now();
    
    // GPU buffers
    float* d_inputLeft = nullptr;
    float* d_inputRight = nullptr;
    float* d_outputLeft = nullptr;
    float* d_outputRight = nullptr;
    float* d_window = nullptr;
    cufftComplex* d_spectrumLeft = nullptr;
    cufftComplex* d_spectrumRight = nullptr;

    // GPU decode buffers
    // BinAccumGPU mirrors the device struct in SpectralProcessor.cu
    float* d_pixelBuffer = nullptr;   // H2D staging for CPU-pixel decode path
    float* d_pixelPhaseAccum = nullptr; // free-running phase per pixel (width*height)
    int    m_pixelBufWidth  = 0;      // current allocation width
    int    m_pixelBufHeight = 0;      // current allocation height
    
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
    int m_limiterMode = 0;           // LimiterMode::None (lossless)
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
