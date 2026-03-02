#include "SpectralProcessor.h"
#include <cuda_runtime.h>
#include <cufft.h>
#include <cmath>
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
    // So synthesis window = analysis_window / 1.5 = analysis_window * (2/3)
    // 
    // More generally, for any hop ratio with Hann window:
    // COLA_factor = (N / hop) * sum(hann^2) / N = (N / hop) * 0.375
    // For hop = N/4: COLA_factor = 4 * 0.375 = 1.5
    float colaFactor = static_cast<float>(m_fftSize) / m_hopSize * 0.375f;
    for (int i = 0; i < m_fftSize; ++i) {
        m_synthesisWindow[i] = m_window[i] / colaFactor;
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
        
        re = spectrumRight[i].x;
        im = spectrumRight[i].y;
        m_currentFrame.rightBins[i].magnitude = sqrtf(re * re + im * im) * nf;
        m_currentFrame.rightBins[i].phase = atan2f(im, re);
        m_currentFrame.rightBins[i].frequency = i * freqResolution;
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
        float mag = frame.leftBins[i].magnitude / nf;
        float phase = frame.leftBins[i].phase;
        spectrumLeft[i].x = mag * cosf(phase);
        spectrumLeft[i].y = mag * sinf(phase);
        
        mag = frame.rightBins[i].magnitude / nf;
        phase = frame.rightBins[i].phase;
        spectrumRight[i].x = mag * cosf(phase);
        spectrumRight[i].y = mag * sinf(phase);
    }
    
    // Copy to GPU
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
    
    // Normalize IFFT output (cuFFT doesn't normalize)
    float invNorm = 1.0f / m_fftSize;
    
    // Safety check: prevent buffer overflow
    const int maxSafeAvailable = m_fftSize * 3;
    if (m_outputAvailable > maxSafeAvailable) {
        std::cerr << "SpectralProcessor: output buffer overflow! Dropping frame. "
                  << "Available: " << m_outputAvailable << " Max: " << maxSafeAvailable << std::endl;
        return;
    }
    
    // Overlap-add to output buffer using monotonic write position
    for (int i = 0; i < m_fftSize; ++i) {
        int outIdx = (m_outputWritePos + i) % (m_fftSize * 4);
        m_outputLeftBuffer[outIdx] += outputLeft[i] * invNorm * m_synthesisWindow[i];
        m_outputRightBuffer[outIdx] += outputRight[i] * invNorm * m_synthesisWindow[i];
    }
    
    // Advance write position by hop size (not full FFT size)
    m_outputWritePos = (m_outputWritePos + m_hopSize) % (m_fftSize * 4);
    m_outputAvailable += m_hopSize;
    
    // Track total samples written for overlap delay calculation
    m_totalSamplesWritten += m_hopSize;
}

int SpectralProcessor::popSamples(float* left, float* right, int maxSamples) {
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
