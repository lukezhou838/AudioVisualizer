#include "SpectralProcessor.h"
#include "HSVEncoder.h"
#include <cuda_runtime.h>
#include <cufft.h>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <iostream>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ============================================================================
// CUDA Error Checking Macros
// ============================================================================

#define CUDA_CHECK(call) do { \
    cudaError_t err = (call); \
    if (err != cudaSuccess) { \
        std::cerr << "CUDA error at " << __FILE__ << ":" << __LINE__ \
                  << " - " << cudaGetErrorString(err) << std::endl; \
        return false; \
    } \
} while(0)

#define CUFFT_CHECK(call) do { \
    cufftResult err = (call); \
    if (err != CUFFT_SUCCESS) { \
        std::cerr << "cuFFT error at " << __FILE__ << ":" << __LINE__ \
                  << " - error code " << static_cast<int>(err) << std::endl; \
        return false; \
    } \
} while(0)

namespace avrt {

// ============================================================================
// CUDA Kernels
// ============================================================================

__global__ void applyWindowKernelImpl(float* signal, const float* window, int size) {
    int idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx < size) {
        signal[idx] *= window[idx];
    }
}

__global__ void overlapAddKernelImpl(float* output, const float* input, const float* window,
                                      int fftSize, int hopSize, int outputOffset) {
    int idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx < fftSize) {
        int outIdx = (outputOffset + idx) % (fftSize * 2);
        atomicAdd(&output[outIdx], input[idx] * window[idx]);
    }
}

__global__ void extractMagnitudePhaseKernelImpl(const cufftComplex* spectrum, 
                                                 float* magnitude, float* phase, int numBins) {
    int idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx < numBins) {
        float re = spectrum[idx].x;
        float im = spectrum[idx].y;
        magnitude[idx] = sqrtf(re * re + im * im);
        phase[idx] = atan2f(im, re);
    }
}

__global__ void applyMagnitudePhaseKernelImpl(cufftComplex* spectrum,
                                               const float* magnitude, const float* phase, int numBins) {
    int idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx < numBins) {
        spectrum[idx].x = magnitude[idx] * cosf(phase[idx]);
        spectrum[idx].y = magnitude[idx] * sinf(phase[idx]);
    }
}

// C wrapper functions
extern "C" {

void applyWindowKernel(float* signal, const float* window, int size, cudaStream_t stream) {
    int blockSize = 256;
    int numBlocks = (size + blockSize - 1) / blockSize;
    applyWindowKernelImpl<<<numBlocks, blockSize, 0, stream>>>(signal, window, size);
}

void overlapAddKernel(float* output, const float* input, const float* window,
                      int fftSize, int hopSize, int outputOffset, cudaStream_t stream) {
    int blockSize = 256;
    int numBlocks = (fftSize + blockSize - 1) / blockSize;
    overlapAddKernelImpl<<<numBlocks, blockSize, 0, stream>>>(output, input, window, 
                                                               fftSize, hopSize, outputOffset);
}

void extractMagnitudePhaseKernel(const cufftComplex* spectrum, float* magnitude,
                                  float* phase, int numBins, cudaStream_t stream) {
    int blockSize = 256;
    int numBlocks = (numBins + blockSize - 1) / blockSize;
    extractMagnitudePhaseKernelImpl<<<numBlocks, blockSize, 0, stream>>>(spectrum, magnitude, phase, numBins);
}

void applyMagnitudePhaseKernel(cufftComplex* spectrum, const float* magnitude,
                                const float* phase, int numBins, cudaStream_t stream) {
    int blockSize = 256;
    int numBlocks = (numBins + blockSize - 1) / blockSize;
    applyMagnitudePhaseKernelImpl<<<numBlocks, blockSize, 0, stream>>>(spectrum, magnitude, phase, numBins);
}

} // extern "C"

// ============================================================================
// SpectralProcessor Implementation
// ============================================================================

SpectralProcessor::SpectralProcessor() {
    cudaStreamCreate(&m_stream);
}

SpectralProcessor::~SpectralProcessor() {
    shutdown();
    cudaStreamDestroy(m_stream);
}

bool SpectralProcessor::initialize(int fftSize, int hopSize, int sampleRate, WindowFunction windowFunc) {
    shutdown();
    
    m_fftSize = fftSize;
    m_hopSize = hopSize;
    m_sampleRate = sampleRate;
    m_numBins = fftSize / 2 + 1;
    
    // Allocate CPU buffers
    m_window.resize(fftSize);
    m_synthesisWindow.resize(fftSize);
    m_inputLeftBuffer.resize(fftSize * 2, 0.0f);
    m_inputRightBuffer.resize(fftSize * 2, 0.0f);
    m_outputLeftBuffer.resize(fftSize * 4, 0.0f);
    m_outputRightBuffer.resize(fftSize * 4, 0.0f);
    
    // Generate window function
    generateWindow(windowFunc);
    
    // Allocate GPU buffers with error checking
    CUDA_CHECK(cudaMalloc(&d_inputLeft, fftSize * sizeof(float)));
    CUDA_CHECK(cudaMalloc(&d_inputRight, fftSize * sizeof(float)));
    CUDA_CHECK(cudaMalloc(&d_outputLeft, fftSize * sizeof(float)));
    CUDA_CHECK(cudaMalloc(&d_outputRight, fftSize * sizeof(float)));
    CUDA_CHECK(cudaMalloc(&d_window, fftSize * sizeof(float)));
    CUDA_CHECK(cudaMalloc(&d_spectrumLeft, m_numBins * sizeof(cufftComplex)));
    CUDA_CHECK(cudaMalloc(&d_spectrumRight, m_numBins * sizeof(cufftComplex)));
    
    // Copy window to GPU
    CUDA_CHECK(cudaMemcpyAsync(d_window, m_window.data(), fftSize * sizeof(float), 
                    cudaMemcpyHostToDevice, m_stream));
    
    // Create cuFFT plans with error checking
    CUFFT_CHECK(cufftPlan1d(&m_forwardPlan, fftSize, CUFFT_R2C, 1));
    CUFFT_CHECK(cufftPlan1d(&m_inversePlan, fftSize, CUFFT_C2R, 1));
    CUFFT_CHECK(cufftSetStream(m_forwardPlan, m_stream));
    CUFFT_CHECK(cufftSetStream(m_inversePlan, m_stream));
    m_planCreated = true;
    
    // Initialize frame
    m_currentFrame.fftSize = fftSize;
    m_currentFrame.sampleRate = sampleRate;
    m_currentFrame.leftBins.resize(m_numBins);
    m_currentFrame.rightBins.resize(m_numBins);
    
    m_inputWritePos = 0;
    m_samplesAccumulated = 0;
    m_outputWritePos = 0;
    m_outputReadPos = 0;
    m_outputAvailable = 0;
    m_totalSamplesWritten = 0;
    
    std::cout << "SpectralProcessor initialized: FFT=" << fftSize 
              << " Hop=" << hopSize << " SR=" << sampleRate 
              << " FPS=" << getFrameRate() << std::endl;
    
    return true;
}

void SpectralProcessor::shutdown() {
    if (m_planCreated) {
        cufftDestroy(m_forwardPlan);
        cufftDestroy(m_inversePlan);
        m_planCreated = false;
    }
    
    if (d_inputLeft) { cudaFree(d_inputLeft); d_inputLeft = nullptr; }
    if (d_inputRight) { cudaFree(d_inputRight); d_inputRight = nullptr; }
    if (d_outputLeft) { cudaFree(d_outputLeft); d_outputLeft = nullptr; }
    if (d_outputRight) { cudaFree(d_outputRight); d_outputRight = nullptr; }
    if (d_window) { cudaFree(d_window); d_window = nullptr; }
    if (d_spectrumLeft) { cudaFree(d_spectrumLeft); d_spectrumLeft = nullptr; }
    if (d_spectrumRight) { cudaFree(d_spectrumRight); d_spectrumRight = nullptr; }
    if (d_pixelPhaseAccum) { cudaFree(d_pixelPhaseAccum); d_pixelPhaseAccum = nullptr; }
    if (d_pixelBuffer) { cudaFree(d_pixelBuffer); d_pixelBuffer = nullptr; m_pixelBufWidth = 0; m_pixelBufHeight = 0; }
}

void SpectralProcessor::generateWindow(WindowFunction func) {
    double sum = 0.0;
    
    for (int i = 0; i < m_fftSize; ++i) {
        double x = static_cast<double>(i) / (m_fftSize - 1);
        double w = 0.0;
        
        switch (func) {
            case WindowFunction::Hann:
                w = 0.5 * (1.0 - cos(2.0 * M_PI * x));
                break;
            case WindowFunction::Hamming:
                w = 0.54 - 0.46 * cos(2.0 * M_PI * x);
                break;
            case WindowFunction::Blackman:
                w = 0.42 - 0.5 * cos(2.0 * M_PI * x) + 0.08 * cos(4.0 * M_PI * x);
                break;
            case WindowFunction::Kaiser:
                // Kaiser window with beta=8
                {
                    double beta = 8.0;
                    double r = 2.0 * i / (m_fftSize - 1) - 1.0;
                    double arg = beta * sqrt(1.0 - r * r);
                    // Approximate I0(x) for small x
                    double I0_arg = 1.0;
                    double term = 1.0;
                    for (int k = 1; k <= 20; ++k) {
                        term *= (arg / (2.0 * k)) * (arg / (2.0 * k));
                        I0_arg += term;
                    }
                    double I0_beta = 1.0;
                    term = 1.0;
                    for (int k = 1; k <= 20; ++k) {
                        term *= (beta / (2.0 * k)) * (beta / (2.0 * k));
                        I0_beta += term;
                    }
                    w = I0_arg / I0_beta;
                }
                break;
        }
        
        m_window[i] = static_cast<float>(w);
        sum += w * w;
    }
    
    // Calculate synthesis window for perfect reconstruction (WOLA - Weighted Overlap-Add)
    // For Hann window with 4x overlap (hop = N/4), the COLA normalization factor is:
    // sum of squared overlapping windows at each position = 1.5
    // We MUST use the actual energy of the chosen window function.
    // COLA_factor = sum(w^2) / hopSize
    double windowEnergySum = 0.0;
    double windowSum = 0.0;
    for (int i = 0; i < m_fftSize; ++i) {
        windowEnergySum += m_window[i] * m_window[i];
        windowSum += m_window[i];
    }
    // Original scalar approximation for Additive Synthesis compatibility
    m_olaCorrectionFactor = static_cast<float>(windowEnergySum / windowSum);

    // DYNAMIC COLA SYNTHESIS WINDOW
    // Automatically perfectly compensates for any overlapping anomalies (like Kaiser ripple)
    for (int i = 0; i < m_fftSize; ++i) {
        float w_sq_sum = 0.0f;
        int base_idx = i % m_hopSize;
        for (int k = base_idx; k < m_fftSize; k += m_hopSize) {
            w_sq_sum += m_window[k] * m_window[k];
        }
        if (w_sq_sum > 1e-7f) {
            m_synthesisWindow[i] = m_window[i] / w_sq_sum;
        } else {
            m_synthesisWindow[i] = 0.0f;
        }
    }
}

void SpectralProcessor::pushSamples(const float* left, const float* right, int numSamples) {
    for (int i = 0; i < numSamples; ++i) {
        m_inputLeftBuffer[m_inputWritePos] = left[i];
        m_inputRightBuffer[m_inputWritePos] = right[i];
        m_inputWritePos = (m_inputWritePos + 1) % (m_fftSize * 2);
        m_samplesAccumulated++;
        
        // Check if we have enough samples for a new frame
        if (m_samplesAccumulated >= m_hopSize && m_samplesAccumulated >= m_fftSize) {
            m_frameReady = true;
        }
    }
}

bool SpectralProcessor::isFrameReady() const {
    return m_frameReady;
}

SpectralFrame SpectralProcessor::getFrame() {
    if (!m_frameReady) return m_currentFrame;
    
    auto startTime = std::chrono::high_resolution_clock::now();
    
    // Copy input data to contiguous buffer for FFT
    std::vector<float> leftData(m_fftSize);
    std::vector<float> rightData(m_fftSize);
    
    int readPos = (m_inputWritePos - m_fftSize + m_fftSize * 2) % (m_fftSize * 2);
    for (int i = 0; i < m_fftSize; ++i) {
        leftData[i] = m_inputLeftBuffer[(readPos + i) % (m_fftSize * 2)];
        rightData[i] = m_inputRightBuffer[(readPos + i) % (m_fftSize * 2)];
    }
    
    // Copy to GPU
    cudaMemcpyAsync(d_inputLeft, leftData.data(), m_fftSize * sizeof(float),
                    cudaMemcpyHostToDevice, m_stream);
    cudaMemcpyAsync(d_inputRight, rightData.data(), m_fftSize * sizeof(float),
                    cudaMemcpyHostToDevice, m_stream);
    
    // Apply window
    applyWindowKernel(d_inputLeft, d_window, m_fftSize, m_stream);
    applyWindowKernel(d_inputRight, d_window, m_fftSize, m_stream);
    
    // Forward FFT
    cufftExecR2C(m_forwardPlan, d_inputLeft, d_spectrumLeft);
    cufftExecR2C(m_forwardPlan, d_inputRight, d_spectrumRight);
    
    // Copy spectrum back to CPU
    std::vector<cufftComplex> spectrumLeft(m_numBins);
    std::vector<cufftComplex> spectrumRight(m_numBins);
    
    cudaMemcpyAsync(spectrumLeft.data(), d_spectrumLeft, m_numBins * sizeof(cufftComplex),
                    cudaMemcpyDeviceToHost, m_stream);
    cudaMemcpyAsync(spectrumRight.data(), d_spectrumRight, m_numBins * sizeof(cufftComplex),
                    cudaMemcpyDeviceToHost, m_stream);
    cudaStreamSynchronize(m_stream);
    
    // Extract magnitude and phase
    float freqResolution = static_cast<float>(m_sampleRate) / m_fftSize;
    float normFactor = 2.0f / m_fftSize;  // Normalization for magnitude (bins 1..N/2-1)
    // DC (bin 0) and Nyquist (bin N/2) have no negative-frequency mirror,
    // so they use 1/N instead of 2/N
    float normFactorDCNyquist = 1.0f / m_fftSize;
    
    for (int i = 0; i < m_numBins; ++i) {
        float nf = (i == 0 || i == m_numBins - 1) ? normFactorDCNyquist : normFactor;
        
        float re = spectrumLeft[i].x;
        float im = spectrumLeft[i].y;
        m_currentFrame.leftBins[i].magnitude = sqrtf(re * re + im * im) * nf;
        m_currentFrame.leftBins[i].phase = atan2f(im, re);
        m_currentFrame.leftBins[i].frequency = i * freqResolution;
        m_currentFrame.leftBins[i].rawReal = re;
        m_currentFrame.leftBins[i].rawImag = im;

        re = spectrumRight[i].x;
        im = spectrumRight[i].y;
        m_currentFrame.rightBins[i].magnitude = sqrtf(re * re + im * im) * nf;
        m_currentFrame.rightBins[i].phase = atan2f(im, re);
        m_currentFrame.rightBins[i].frequency = i * freqResolution;
        m_currentFrame.rightBins[i].rawReal = re;
        m_currentFrame.rightBins[i].rawImag = im;
    }

    m_currentFrame.timestamp = static_cast<double>(m_samplesAccumulated) / m_sampleRate;

    m_frameReady = false;
    m_samplesAccumulated -= m_hopSize;

    auto endTime = std::chrono::high_resolution_clock::now();

    m_lastFFTTimeMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
    
    return m_currentFrame;
}

void SpectralProcessor::setProcessedFrame(const SpectralFrame& frame) {
    m_processedFrame = frame;
    m_processedFrameAvailable = true;
    
    // Perform inverse FFT
    std::vector<cufftComplex> spectrumLeft(m_numBins);
    std::vector<cufftComplex> spectrumRight(m_numBins);
    
    for (int i = 0; i < m_numBins; ++i) {
        // Use matching normalization factor: DC and Nyquist use 1/N, others use 2/N
        float nf = (i == 0 || i == m_numBins - 1) ? (1.0f / m_fftSize) : (2.0f / m_fftSize);
        // BYPASS mag/phase reconstruction if raw data is available
        if (frame.leftBins[i].rawReal != 0.0f || frame.leftBins[i].rawImag != 0.0f) {
            spectrumLeft[i].x = frame.leftBins[i].rawReal;
            spectrumLeft[i].y = frame.leftBins[i].rawImag;
        } else {
            float mag = frame.leftBins[i].magnitude / nf;
            float phase = frame.leftBins[i].phase;
            spectrumLeft[i].x = mag * cosf(phase);
            spectrumLeft[i].y = mag * sinf(phase);
        }

        if (frame.rightBins[i].rawReal != 0.0f || frame.rightBins[i].rawImag != 0.0f) {
            spectrumRight[i].x = frame.rightBins[i].rawReal;
            spectrumRight[i].y = frame.rightBins[i].rawImag;
        } else {
            float mag = frame.rightBins[i].magnitude / nf;
            float phase = frame.rightBins[i].phase;
            spectrumRight[i].x = mag * cosf(phase);
            spectrumRight[i].y = mag * sinf(phase);
        }
    }
    cudaMemcpyAsync(d_spectrumLeft, spectrumLeft.data(), m_numBins * sizeof(cufftComplex),
                    cudaMemcpyHostToDevice, m_stream);
    cudaMemcpyAsync(d_spectrumRight, spectrumRight.data(), m_numBins * sizeof(cufftComplex),
                    cudaMemcpyHostToDevice, m_stream);
    
    // Inverse FFT
    cufftExecC2R(m_inversePlan, d_spectrumLeft, d_outputLeft);
    cufftExecC2R(m_inversePlan, d_spectrumRight, d_outputRight);
    
    // Copy result back
    std::vector<float> outputLeft(m_fftSize);
    std::vector<float> outputRight(m_fftSize);
    
    cudaMemcpyAsync(outputLeft.data(), d_outputLeft, m_fftSize * sizeof(float),
                    cudaMemcpyDeviceToHost, m_stream);
    cudaMemcpyAsync(outputRight.data(), d_outputRight, m_fftSize * sizeof(float),
                    cudaMemcpyDeviceToHost, m_stream);
    cudaStreamSynchronize(m_stream);
    
    performOverlapAdd(outputLeft.data(), outputRight.data());
}

void SpectralProcessor::performOverlapAdd(const float* outputLeft, const float* outputRight) {
    // Safety check: prevent buffer overflow — use larger threshold to avoid
    // dropping frames unnecessarily (old value was m_fftSize * 3).
    // The overlap-add ring is m_fftSize * 4 elements; we allow up to
    // m_fftSize * 3.5 before dropping to leave a half-FFT safety margin.
    const int maxSafeAvailable = static_cast<int>(m_fftSize * 3.5f);
    if (m_outputAvailable > maxSafeAvailable) {
        std::cerr << "SpectralProcessor: output buffer overflow! Dropping frame. "
                  << "Available: " << m_outputAvailable << " Max: " << maxSafeAvailable << std::endl;
        m_diagOlaDropCount++;
        return;
    }

    // OLA diagnostics: track frame rate and peak amplitude
    m_diagOlaFrameCount++;
    float framePeak = 0.0f;
    for (int i = 0; i < m_fftSize; ++i) {
        float v = std::max(std::abs(outputLeft[i]), std::abs(outputRight[i]));
        if (v > framePeak) framePeak = v;
    }
    if (framePeak > m_diagOlaPeakMax) m_diagOlaPeakMax = framePeak;
    auto now = std::chrono::steady_clock::now();
    float elapsed = std::chrono::duration<float>(now - m_diagOlaLastReport).count();
    if (elapsed >= 5.0f) {
        float olaFps = m_diagOlaFrameCount / elapsed;
        float popFps = m_diagPopCount / elapsed;
        float expectedFps = (float)m_sampleRate / m_hopSize;
        std::cout << "[OLA DIAG] " << olaFps << " OLA fps (expected " << expectedFps
                  << "), pops=" << m_diagPopCount << " (" << m_diagPopSamples << " samples)"
                  << ", drops=" << m_diagOlaDropCount
                  << ", peakMax=" << m_diagOlaPeakMax
                  << ", outAvail=" << m_outputAvailable
                  << std::endl;
        m_diagOlaFrameCount = 0;
        m_diagOlaDropCount = 0;
        m_diagPopCount = 0;
        m_diagPopSamples = 0;
        m_diagOlaPeakMax = 0.0f;
        m_diagOlaLastReport = now;
    }

    // Store a copy for repeatLastFrame() hold behavior
    if (m_lastOlaLeft.size() != static_cast<size_t>(m_fftSize)) {
        m_lastOlaLeft.resize(m_fftSize);
        m_lastOlaRight.resize(m_fftSize);
    }
    std::memcpy(m_lastOlaLeft.data(), outputLeft, m_fftSize * sizeof(float));
    std::memcpy(m_lastOlaRight.data(), outputRight, m_fftSize * sizeof(float));
    m_hasLastOla = true;
    
    // Normalize IFFT output (cuFFT doesn't normalize) and overlap-add
    float invNorm = 1.0f / m_fftSize;
    for (int i = 0; i < m_fftSize; ++i) {
        int outIdx = (m_outputWritePos + i) % (m_fftSize * 4);
        m_outputLeftBuffer[outIdx]  += outputLeft[i]  * invNorm * m_synthesisWindow[i];
        m_outputRightBuffer[outIdx] += outputRight[i] * invNorm * m_synthesisWindow[i];
    }
    
    // Advance write position by hop size (not full FFT size)
    m_outputWritePos = (m_outputWritePos + m_hopSize) % (m_fftSize * 4);
    m_outputAvailable += m_hopSize;
    
    // COLA CHECK: read back the value at the CURRENT read position to verify
    // that all 4 contributions have been summed correctly. At the read position,
    // the cumulative hann sum should be ~2.0/1.5=1.333 (synthesis window).
    {
        static int colaCheckCount = 0;
        static float colaSumMin = 1e10f, colaSumMax = 0.0f;
        // Sample the OLA buffer at readPos + hopSize/2 (middle of next pop batch)
        int checkPos = (m_outputReadPos + m_hopSize / 2) % (m_fftSize * 4);
        float olaVal = std::abs(m_outputLeftBuffer[checkPos]);
        if (olaVal > 0.001f) {
            if (olaVal < colaSumMin) colaSumMin = olaVal;
            if (olaVal > colaSumMax) colaSumMax = olaVal;
        }
        if (++colaCheckCount % 235 == 0 && colaSumMin < 1e9f) {
            float ratio = (colaSumMin > 0.0f) ? colaSumMax / colaSumMin : 0.0f;
            std::cout << "[COLA CHECK] olaValMin=" << colaSumMin
                      << " olaValMax=" << colaSumMax
                      << " ratio=" << ratio << "x"
                      << " readPos=" << m_outputReadPos
                      << " writePos=" << m_outputWritePos
                      << " avail=" << m_outputAvailable << std::endl;
            colaSumMin = 1e10f;
            colaSumMax = 0.0f;
        }
    }
    
    // Track total samples written for overlap delay calculation
    m_totalSamplesWritten += m_hopSize;
}

// NOTE: repeatLastFrame() is defined below the anonymous namespace (after line ~716)
// because it references BinAccumGPU and additiveSynthesisKernel from that namespace.

// ============================================================================
// GPU Decode Kernels (HSV scatter-reduce → finalize → IFFT path)
// ============================================================================

namespace {

// Per-bin accumulator on the GPU.
// maxSatRaw uses the atomicMax-on-uint trick: for non-negative IEEE-754 floats,
// the bit representation is monotone, so atomicMax on the raw bits is correct.

__global__ void copyTextureToBufferKernel(cudaTextureObject_t texObj, float* pixelBuffer, int w, int h) {
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;
    if(x < w && y < h) {
        float4 px = tex2D<float4>(texObj, x, y);
        int idx = (y * w + x) * 4;
        pixelBuffer[idx]   = px.x;
        pixelBuffer[idx+1] = px.y;
        pixelBuffer[idx+2] = px.z;
        pixelBuffer[idx+3] = px.w;
    }
}

__global__ void perPixelSynthesisKernel(
    const float* pixelBuffer,
    float* outputLeft, float* outputRight,
    int width, int height, int fftSize,
    float sampleRate,
    float minDb, float maxDb,
    float* pixelPhaseAccum, int hopSize,
    float logMin, float logRange,
    float safeMinFreq, float linRange,
    int useLogFrequency,
    float invWidthM1,
    float invMaxEncodeHue,
    bool isRepeatFrame)
{
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= width || y >= height) return;
    int pIdx = y * width + x;

    int idx = pIdx * 4;
    float r = pixelBuffer[idx];
    float g = pixelBuffer[idx+1];
    float b = pixelBuffer[idx+2];
    float a = pixelBuffer[idx+3];

    if (a < 0.5f) return;
    if ((r + g + b) * 0.333333f < 1e-7f) return;

    float vv  = fmaxf(fmaxf(r, g), b);
    float minC = fminf(fminf(r, g), b);
    float delta = vv - minC;
    float sv = (vv > 1e-7f) ? (delta / vv) : 0.0f;
    if (sv < 1e-7f) return;

    float hv;
    if (delta < 1e-4f) { hv = 0.0f; }
    else if (vv == r) { hv = (g - b) / delta; if (hv < 0.0f) hv += 6.0f; }
    else if (vv == g) { hv = 2.0f + (b - r) / delta; }
    else { hv = 4.0f + (r - g) / delta; }
    hv = fmaxf(0.0f, fminf(1.0f, hv / 6.0f));

    hv = fminf(hv * invMaxEncodeHue, 1.0f);

    float freq;
    if (useLogFrequency) { freq = exp10f(logMin + hv * logRange); }
    else { freq = safeMinFreq + hv * linRange; }

    float pan = x * invWidthM1;
    
    // saturation -> dB -> linear amplitude
    float db = minDb + sv * (maxDb - minDb);
    float magnitude = exp2f(db * 0.16609640f);

    float fftSizeF = (float)fftSize; // V5: OLA correction completely removed, pure magnitude

    float phase;
    if (!isRepeatFrame) {
        float normalized = fmaxf(0.0f, fminf(1.0f, (vv - 1e-6f) / (1.0f - 1e-6f)));
        phase = normalized * 6.2831853071795864f - 3.1415926535897932f;
    } else {
        phase = pixelPhaseAccum[pIdx];
    }
    
    float phaseAdv = 2.0f * 3.14159265f * freq * (float)hopSize / sampleRate;
    float nextPhase = phase + phaseAdv;
    nextPhase = nextPhase - 6.283185307f * floorf(nextPhase / 6.283185307f);
    pixelPhaseAccum[pIdx] = nextPhase;

    float magMult = 2.0f;
    float leftAmp  = magnitude * magMult * (1.0f - pan) * fftSizeF;
    float rightAmp = magnitude * magMult * pan           * fftSizeF;

    float phaseInc = 2.0f * 3.141592653589793f * freq / sampleRate;

    for (int n = 0; n < fftSize; ++n) {
        float samplePhase = phase + phaseInc * (float)n;
        float s = __cosf(samplePhase);
        // Only one atomicAdd directly per output sample across ALL frequencies
        atomicAdd(&outputLeft[n],  s * leftAmp);
        atomicAdd(&outputRight[n], s * rightAmp);
    }
}

} // anonymous namespace

void SpectralProcessor::repeatLastFrame() {
    if (m_hasDecodedFrame && d_pixelPhaseAccum && d_pixelBuffer && m_pixelBufWidth > 0 && m_pixelBufHeight > 0) {
        cudaMemsetAsync(d_outputLeft,  0, m_fftSize * sizeof(float), m_stream);
        cudaMemsetAsync(d_outputRight, 0, m_fftSize * sizeof(float), m_stream);

        int totalPixels = m_pixelBufWidth * m_pixelBufHeight;
        dim3 block(16, 16);
        dim3 grid((m_pixelBufWidth  + 15) / 16, (m_pixelBufHeight + 15) / 16);
        
        perPixelSynthesisKernel<<<grid, block, 0, m_stream>>>(
            d_pixelBuffer, d_outputLeft, d_outputRight,
            m_pixelBufWidth, m_pixelBufHeight, m_fftSize,
            (float)m_sampleRate, m_lastMinDb, m_lastMaxDb,
            d_pixelPhaseAccum, m_hopSize,
            m_lastLogMin, m_lastLogRange,
            m_lastSafeMinFreq, m_lastLinRange,
            m_lastUseLogFrequency,
            m_lastInvWidthM1, m_lastInvMaxEncodeHue,
            true); // true = isRepeatFrame

        std::vector<float> outputLeft(m_fftSize);
        std::vector<float> outputRight(m_fftSize);
        cudaMemcpyAsync(outputLeft.data(),  d_outputLeft,  m_fftSize * sizeof(float), cudaMemcpyDeviceToHost, m_stream);
        cudaMemcpyAsync(outputRight.data(), d_outputRight, m_fftSize * sizeof(float), cudaMemcpyDeviceToHost, m_stream);
        cudaStreamSynchronize(m_stream);

        performOverlapAdd(outputLeft.data(), outputRight.data());
    } else if (m_hasLastOla) {
        performOverlapAdd(m_lastOlaLeft.data(), m_lastOlaRight.data());
    }
}

bool SpectralProcessor::decodeVisualAndSetFrame(
    cudaArray_t inputArray, int width, int height, const EncodingParams& params)
{
    // Create texture object from the CUDA array (RGBA32F, non-normalised coords)
    cudaResourceDesc resDesc = {};
    resDesc.resType         = cudaResourceTypeArray;
    resDesc.res.array.array = inputArray;

    cudaTextureDesc texDesc = {};
    texDesc.addressMode[0]  = cudaAddressModeClamp;
    texDesc.addressMode[1]  = cudaAddressModeClamp;
    texDesc.filterMode      = cudaFilterModePoint;
    texDesc.readMode        = cudaReadModeElementType;
    texDesc.normalizedCoords = 0;

    cudaTextureObject_t texObj = 0;
    if (cudaCreateTextureObject(&texObj, &resDesc, &texDesc, nullptr) != cudaSuccess)
        return false;

    bool ok = decodeFromTexture(texObj, width, height, params);
    cudaDestroyTextureObject(texObj);
    return ok;
}

// ============================================================================
// decodeVisualAndSetFrame (CPU pixels variant — SharedMemory / fallback path)
// ============================================================================

bool SpectralProcessor::decodeVisualAndSetFrame(
    const float* cpuPixelsRGBA, int width, int height, const EncodingParams& params)
{
    // Resize H2D pixel staging buffer if needed
    if (!d_pixelBuffer || width != m_pixelBufWidth || height != m_pixelBufHeight) {
        if (d_pixelBuffer) { cudaFree(d_pixelBuffer); d_pixelBuffer = nullptr; }
        size_t bytes = static_cast<size_t>(width) * height * 4 * sizeof(float);
        if (cudaMalloc(&d_pixelBuffer, bytes) != cudaSuccess) return false;
        m_pixelBufWidth  = width;
        m_pixelBufHeight = height;
    }

    // Upload pixels to GPU
    size_t bytes = static_cast<size_t>(width) * height * 4 * sizeof(float);
    if (cudaMemcpyAsync(d_pixelBuffer, cpuPixelsRGBA, bytes,
                        cudaMemcpyHostToDevice, m_stream) != cudaSuccess)
        return false;

    // Create a 2D CUDA array from the linear buffer so we can use a texture object
    cudaChannelFormatDesc chanDesc = cudaCreateChannelDesc<float4>();
    cudaArray_t arr = nullptr;
    if (cudaMallocArray(&arr, &chanDesc, width, height) != cudaSuccess) return false;

    {
        cudaError_t cpyErr = cudaMemcpy2DToArrayAsync(arr, 0, 0,
            d_pixelBuffer, width * 4 * sizeof(float),
            width * 4 * sizeof(float), height,
            cudaMemcpyDeviceToDevice, m_stream);
        if (cpyErr != cudaSuccess) {
            std::cerr << "[SpectralProcessor] cudaMemcpy2DToArrayAsync failed: "
                      << cudaGetErrorString(cpyErr) << std::endl;
            cudaGetLastError(); // clear sticky CUDA error so the stream recovers
            cudaFreeArray(arr);
            return false;
        }
    }

    cudaResourceDesc resDesc = {};
    resDesc.resType         = cudaResourceTypeArray;
    resDesc.res.array.array = arr;

    cudaTextureDesc texDesc = {};
    texDesc.addressMode[0]  = cudaAddressModeClamp;
    texDesc.addressMode[1]  = cudaAddressModeClamp;
    texDesc.filterMode      = cudaFilterModePoint;
    texDesc.readMode        = cudaReadModeElementType;
    texDesc.normalizedCoords = 0;

    cudaTextureObject_t texObj = 0;
    bool ok = false;
    if (cudaCreateTextureObject(&texObj, &resDesc, &texDesc, nullptr) == cudaSuccess) {
        ok = decodeFromTexture(texObj, width, height, params);
        cudaDestroyTextureObject(texObj);
    }
    cudaFreeArray(arr);
    return ok;
}

// ============================================================================
// decodeFromTexture — shared implementation for both overloads
// ============================================================================

bool SpectralProcessor::decodeFromTexture(
    cudaTextureObject_t texObj, int width, int height, const EncodingParams& params)
{
    // V5 Refactor: NO BIN QUANTIZATION, PIXEL DOMAIN SYNTHESIS
    
    // Allocate pixel buffer and phase accumulator dynamically
    int numPixels = width * height;
    if (!d_pixelBuffer || width != m_pixelBufWidth || height != m_pixelBufHeight) {
        if (d_pixelBuffer) { cudaFree(d_pixelBuffer); d_pixelBuffer = nullptr; }
        if (d_pixelPhaseAccum) { cudaFree(d_pixelPhaseAccum); d_pixelPhaseAccum = nullptr; }
        
        size_t pixelBytes = static_cast<size_t>(numPixels) * 4 * sizeof(float);
        if (cudaMalloc(&d_pixelBuffer, pixelBytes) != cudaSuccess) return false;
        
        if (cudaMalloc(&d_pixelPhaseAccum, numPixels * sizeof(float)) != cudaSuccess) return false;
        
        m_pixelBufWidth  = width;
        m_pixelBufHeight = height;
    }
    
    // Copy the texture to flat pixel buffer
    dim3 block(16, 16);
    dim3 grid((width  + 15) / 16, (height + 15) / 16);
    avrt::copyTextureToBufferKernel<<<grid, block, 0, m_stream>>>(texObj, d_pixelBuffer, width, height);

    float safeMinFreq = params.useLogFrequency ? fmaxf(0.01f, params.minFreq) : fmaxf(0.0f, params.minFreq);
    float safeMaxFreq = fmaxf(safeMinFreq + 1.0f, params.maxFreq);
    float logMin  = 0.0f, logRange = 1.0f;
    float linRange = safeMaxFreq - safeMinFreq;
    if (params.useLogFrequency) {
        logMin  = log10f(safeMinFreq);
        float logMax = log10f(safeMaxFreq);
        logRange = fmaxf(0.001f, logMax - logMin);
    }
    float invWidthM1 = 1.0f / fmaxf(1.0f, (float)(width - 1));
    float invMaxEncodeHue = 1.0f / HSVEncoder::MAX_ENCODE_HUE;

    cudaMemsetAsync(d_outputLeft,  0, m_fftSize * sizeof(float), m_stream);
    cudaMemsetAsync(d_outputRight, 0, m_fftSize * sizeof(float), m_stream);

    // Save state for repeatLastFrame
    m_lastMinDb = params.minDb;
    m_lastMaxDb = params.maxDb;
    m_lastLogMin = logMin;
    m_lastLogRange = logRange;
    m_lastSafeMinFreq = safeMinFreq;
    m_lastLinRange = linRange;
    m_lastUseLogFrequency = params.useLogFrequency ? 1 : 0;
    m_lastInvWidthM1 = invWidthM1;
    m_lastInvMaxEncodeHue = invMaxEncodeHue;
    m_lastIsExternalSource = params.isExternalSource ? 1 : 0;
    m_hasDecodedFrame = true;

    // Per-pixel additive synthesis
    avrt::perPixelSynthesisKernel<<<grid, block, 0, m_stream>>>(
        d_pixelBuffer, d_outputLeft, d_outputRight,
        width, height, m_fftSize,
        (float)m_sampleRate, params.minDb, params.maxDb,
        d_pixelPhaseAccum, m_hopSize,
        logMin, logRange,
        safeMinFreq, linRange,
        m_lastUseLogFrequency,
        invWidthM1, invMaxEncodeHue,
        false); // false = isRepeatFrame (so phase is taken from V)

    std::vector<float> outputLeft(m_fftSize);
    std::vector<float> outputRight(m_fftSize);
    cudaMemcpyAsync(outputLeft.data(),  d_outputLeft,  m_fftSize * sizeof(float), cudaMemcpyDeviceToHost, m_stream);
    cudaMemcpyAsync(outputRight.data(), d_outputRight, m_fftSize * sizeof(float), cudaMemcpyDeviceToHost, m_stream);
    cudaStreamSynchronize(m_stream);

    performOverlapAdd(outputLeft.data(), outputRight.data());
    return true;
}

int SpectralProcessor::popSamples(float* left, float* right, int maxSamples) {
    int _retCount = 0;
    // For correct overlap-add, each buffer position needs contributions from
    // (fftSize/hopSize) overlapping frames. A position first written by frame K
    // receives its last contribution from frame K + (fftSize/hopSize - 1).
    // Each frame advances writePos by hopSize, so the last contribution arrives
    // after (fftSize - hopSize) additional samples have been written.
    //
    // Therefore, we must delay reading by (fftSize - hopSize) samples to ensure
    // all overlapping frames have contributed to each position.
    // Delay reading by (fftSize - hopSize) samples to ensure all overlapping
    // frames have contributed to each buffer position before it's read.
    int overlapDelay = m_fftSize - m_hopSize;
    int readable = std::max(0, m_outputAvailable - overlapDelay);
    int samplesToReturn = std::min(maxSamples, readable);
    if (samplesToReturn > 0) {
        m_diagPopCount++;
        m_diagPopSamples += samplesToReturn;
    }
    
    for (int i = 0; i < samplesToReturn; ++i) {
        float l = m_outputLeftBuffer[m_outputReadPos];
        float r = m_outputRightBuffer[m_outputReadPos];
        
        // Apply output limiter based on selected mode
        switch (m_limiterMode) {
            case 0: // None - raw output, no limiting
                break;
                
            case 1: // SoftClip - tanh soft clipping
            {
                if (std::abs(l) > m_limiterThreshold) {
                    float range = 1.0f - m_limiterThreshold;
                    l = std::copysign(m_limiterThreshold + range * 
                        std::tanh(1.25f * (std::abs(l) - m_limiterThreshold) / range), l);
                }
                if (std::abs(r) > m_limiterThreshold) {
                    float range = 1.0f - m_limiterThreshold;
                    r = std::copysign(m_limiterThreshold + range * 
                        std::tanh(1.25f * (std::abs(r) - m_limiterThreshold) / range), r);
                }
                break;
            }
            
            case 2: // TapeSaturation - gradual tape-style compression
            {
                // Tape saturation uses a softer curve that starts compressing earlier
                // Similar to analog tape where saturation is gradual and musical
                float threshold = m_limiterThreshold * 0.625f; // Start earlier (e.g., 0.5 for default 0.8)
                float range = 1.0f - threshold;
                if (std::abs(l) > threshold) {
                    l = std::copysign(threshold + range * 
                        std::tanh(0.8f * (std::abs(l) - threshold) / range), l);
                }
                if (std::abs(r) > threshold) {
                    r = std::copysign(threshold + range * 
                        std::tanh(0.8f * (std::abs(r) - threshold) / range), r);
                }
                break;
            }
            
            case 3: // AnalogWarmth - even-harmonic distortion
            {
                // Asymmetric saturation that generates even harmonics (2nd, 4th)
                // f(x) = tanh(x) + k*x^2 provides warmth
                // The x^2 term adds asymmetry = even harmonics
                float threshold = m_limiterThreshold * 0.75f;
                float k = 0.15f; // Even harmonic amount
                
                // Positive half: enhanced saturation with even harmonics
                auto warmSaturate = [threshold, k](float x) -> float {
                    float sign = (x >= 0.0f) ? 1.0f : -1.0f;
                    float ax = std::abs(x);
                    if (ax > threshold) {
                        float range = 1.0f - threshold;
                        float compressed = threshold + range * 
                            std::tanh(0.9f * (ax - threshold) / range);
                        // Add even-harmonic asymmetry (positive bias)
                        compressed += k * compressed * compressed * sign;
                        return std::copysign(std::min(compressed, 1.0f), x);
                    }
                    // Below threshold: subtle warmth via soft knee
                    return x + k * x * std::abs(x);
                };
                
                l = warmSaturate(l);
                r = warmSaturate(r);
                
                // Final clamp to prevent any overshoot
                l = std::clamp(l, -1.0f, 1.0f);
                r = std::clamp(r, -1.0f, 1.0f);
                break;
            }
            
            case 4: // Lookahead - limiter with lookahead and smooth release
            {
                // Scan ahead in the buffer to anticipate peaks
                constexpr int lookaheadSamples = 48; // ~1ms at 48kHz
                float peakLevel = std::max(std::abs(l), std::abs(r));
                
                int maxLookahead = std::min(lookaheadSamples, samplesToReturn - i);
                for (int la = 1; la < maxLookahead; ++la) {
                    int laIdx = (m_outputReadPos + la) % (m_fftSize * 4);
                    float laL = std::abs(m_outputLeftBuffer[laIdx]);
                    float laR = std::abs(m_outputRightBuffer[laIdx]);
                    peakLevel = std::max(peakLevel, std::max(laL, laR));
                }
                
                if (peakLevel > m_limiterThreshold) {
                    float targetGain = m_limiterThreshold / peakLevel;
                    if (targetGain < m_lookaheadGain) {
                        // Attack: fast (settle in ~1ms)
                        m_lookaheadGain += (targetGain - m_lookaheadGain) * 0.3f;
                    }
                } else {
                    // Release: slow (~50ms)
                    m_lookaheadGain += (1.0f - m_lookaheadGain) * 0.001f;
                }
                
                m_lookaheadGain = std::clamp(m_lookaheadGain, 0.01f, 1.0f);
                l *= m_lookaheadGain;
                r *= m_lookaheadGain;
                break;
            }
            
            default: // Fallback to soft clip
            {
                if (std::abs(l) > 0.8f) {
                    l = std::copysign(0.8f + 0.2f * std::tanh(1.25f * (std::abs(l) - 0.8f) / 0.2f), l);
                }
                if (std::abs(r) > 0.8f) {
                    r = std::copysign(0.8f + 0.2f * std::tanh(1.25f * (std::abs(r) - 0.8f) / 0.2f), r);
                }
                break;
            }
        }
        
        left[i] = l;
        right[i] = r;
        
        // Clear the buffer position for next overlap-add
        m_outputLeftBuffer[m_outputReadPos] = 0.0f;
        m_outputRightBuffer[m_outputReadPos] = 0.0f;
        
        m_outputReadPos = (m_outputReadPos + 1) % (m_fftSize * 4);
    }
    
    m_outputAvailable -= samplesToReturn;
    
    return samplesToReturn;
}
} // namespace avrt
