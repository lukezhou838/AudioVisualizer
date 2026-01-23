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
    
    // Allocate GPU buffers
    cudaMalloc(&d_inputLeft, fftSize * sizeof(float));
    cudaMalloc(&d_inputRight, fftSize * sizeof(float));
    cudaMalloc(&d_outputLeft, fftSize * sizeof(float));
    cudaMalloc(&d_outputRight, fftSize * sizeof(float));
    cudaMalloc(&d_window, fftSize * sizeof(float));
    cudaMalloc(&d_spectrumLeft, m_numBins * sizeof(cufftComplex));
    cudaMalloc(&d_spectrumRight, m_numBins * sizeof(cufftComplex));
    
    // Copy window to GPU
    cudaMemcpyAsync(d_window, m_window.data(), fftSize * sizeof(float), 
                    cudaMemcpyHostToDevice, m_stream);
    
    // Create cuFFT plans
    cufftPlan1d(&m_forwardPlan, fftSize, CUFFT_R2C, 1);
    cufftPlan1d(&m_inversePlan, fftSize, CUFFT_C2R, 1);
    cufftSetStream(m_forwardPlan, m_stream);
    cufftSetStream(m_inversePlan, m_stream);
    m_planCreated = true;
    
    // Initialize frame
    m_currentFrame.fftSize = fftSize;
    m_currentFrame.sampleRate = sampleRate;
    m_currentFrame.leftBins.resize(m_numBins);
    m_currentFrame.rightBins.resize(m_numBins);
    
    m_inputWritePos = 0;
    m_samplesAccumulated = 0;
    m_outputReadPos = 0;
    m_outputAvailable = 0;
    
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
    
    // Calculate synthesis window for perfect reconstruction
    // Using Princen-Bradley condition for COLA
    float hopRatio = static_cast<float>(m_hopSize) / m_fftSize;
    for (int i = 0; i < m_fftSize; ++i) {
        m_synthesisWindow[i] = m_window[i] * hopRatio;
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
    float normFactor = 2.0f / m_fftSize;  // Normalization for magnitude
    
    for (int i = 0; i < m_numBins; ++i) {
        float re = spectrumLeft[i].x;
        float im = spectrumLeft[i].y;
        m_currentFrame.leftBins[i].magnitude = sqrtf(re * re + im * im) * normFactor;
        m_currentFrame.leftBins[i].phase = atan2f(im, re);
        m_currentFrame.leftBins[i].frequency = i * freqResolution;
        
        re = spectrumRight[i].x;
        im = spectrumRight[i].y;
        m_currentFrame.rightBins[i].magnitude = sqrtf(re * re + im * im) * normFactor;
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
        float mag = frame.leftBins[i].magnitude / (2.0f / m_fftSize);
        float phase = frame.leftBins[i].phase;
        spectrumLeft[i].x = mag * cosf(phase);
        spectrumLeft[i].y = mag * sinf(phase);
        
        mag = frame.rightBins[i].magnitude / (2.0f / m_fftSize);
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
    
    // Overlap-add to output buffer
    for (int i = 0; i < m_fftSize; ++i) {
        int outIdx = (m_outputReadPos + m_outputAvailable + i) % (m_fftSize * 4);
        m_outputLeftBuffer[outIdx] += outputLeft[i] * invNorm * m_synthesisWindow[i];
        m_outputRightBuffer[outIdx] += outputRight[i] * invNorm * m_synthesisWindow[i];
    }
    
    m_outputAvailable += m_hopSize;
}

int SpectralProcessor::popSamples(float* left, float* right, int maxSamples) {
    int samplesToReturn = std::min(maxSamples, m_outputAvailable);
    
    for (int i = 0; i < samplesToReturn; ++i) {
        left[i] = m_outputLeftBuffer[m_outputReadPos];
        right[i] = m_outputRightBuffer[m_outputReadPos];
        
        // Clear the buffer position for next overlap-add
        m_outputLeftBuffer[m_outputReadPos] = 0.0f;
        m_outputRightBuffer[m_outputReadPos] = 0.0f;
        
        m_outputReadPos = (m_outputReadPos + 1) % (m_fftSize * 4);
    }
    
    m_outputAvailable -= samplesToReturn;
    return samplesToReturn;
}

} // namespace avrt
