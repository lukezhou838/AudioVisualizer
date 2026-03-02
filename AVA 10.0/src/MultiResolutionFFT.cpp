#include "MultiResolutionFFT.h"
#include <cmath>
#include <algorithm>
#include <iostream>
#include <chrono>

namespace avrt {

constexpr float PI = 3.141592653589793f;

MultiResolutionFFT::MultiResolutionFFT() {
    cudaStreamCreate(&m_stream);
}

MultiResolutionFFT::~MultiResolutionFFT() {
    shutdown();
    cudaStreamDestroy(m_stream);
}

int MultiResolutionFFT::addBand(float minFreq, float maxFreq, int fftSize, int hopSize) {
    if (m_initialized) {
        std::cerr << "MultiResolutionFFT: Cannot add bands after initialization\n";
        return -1;
    }
    
    // Validate parameters
    if (minFreq >= maxFreq || fftSize <= 0 || hopSize <= 0 || hopSize > fftSize) {
        std::cerr << "MultiResolutionFFT: Invalid band parameters\n";
        return -1;
    }
    
    FrequencyBand band;
    band.minFreq = minFreq;
    band.maxFreq = maxFreq;
    band.fftSize = fftSize;
    band.hopSize = hopSize;
    band.numBins = 0;  // Will be computed during initialize()
    band.firstBin = 0; // Will be computed during initialize()
    
    m_bands.push_back(band);
    m_bandStates.emplace_back();
    
    return static_cast<int>(m_bands.size()) - 1;
}

void MultiResolutionFFT::generateWindow(BandState& state, int size) {
    state.window.resize(size);
    // Hann window
    for (int i = 0; i < size; ++i) {
        state.window[i] = 0.5f * (1.0f - std::cos(2.0f * PI * i / (size - 1)));
    }
}

bool MultiResolutionFFT::initialize(int sampleRate) {
    if (m_bands.empty()) {
        std::cerr << "MultiResolutionFFT: No bands configured\n";
        return false;
    }
    
    m_sampleRate = sampleRate;
    
    // Sort bands by frequency (should already be sorted, but ensure it)
    std::sort(m_bands.begin(), m_bands.end(), 
              [](const FrequencyBand& a, const FrequencyBand& b) {
                  return a.minFreq < b.minFreq;
              });
    
    // Calculate bin ranges for each band
    m_totalBins = 0;
    int slowestHop = 0;
    
    for (size_t i = 0; i < m_bands.size(); ++i) {
        auto& band = m_bands[i];
        auto& state = m_bandStates[i];
        
        float freqPerBin = static_cast<float>(sampleRate) / band.fftSize;
        
        // Calculate which bins from this FFT fall within the band's frequency range
        int minBin = static_cast<int>(std::ceil(band.minFreq / freqPerBin));
        int maxBin = static_cast<int>(std::floor(band.maxFreq / freqPerBin));
        maxBin = std::min(maxBin, band.fftSize / 2);
        
        band.firstBin = m_totalBins;
        band.numBins = maxBin - minBin + 1;
        m_totalBins += band.numBins;
        
        // Track slowest band (largest hop relative to FFT size)
        if (band.hopSize > slowestHop) {
            slowestHop = band.hopSize;
            m_masterBandIndex = static_cast<int>(i);
        }
        
        // Initialize band state
        state.inputLeft.resize(band.fftSize, 0.0f);
        state.inputRight.resize(band.fftSize, 0.0f);
        state.inputWritePos = 0;
        
        state.magnitudesLeft.resize(band.fftSize / 2 + 1);
        state.magnitudesRight.resize(band.fftSize / 2 + 1);
        state.phasesLeft.resize(band.fftSize / 2 + 1);
        state.phasesRight.resize(band.fftSize / 2 + 1);
        
        // Pre-allocate temporary buffers to avoid allocations in hot path
        state.contiguousLeft.resize(band.fftSize);
        state.contiguousRight.resize(band.fftSize);
        state.spectrumLeft.resize(band.fftSize / 2 + 1);
        state.spectrumRight.resize(band.fftSize / 2 + 1);
        
        generateWindow(state, band.fftSize);
        
        // Create per-band CUDA stream for parallel execution
        cudaStreamCreate(&state.stream);
        
        // Allocate GPU buffers
        cudaMalloc(&state.d_inputLeft, band.fftSize * sizeof(float));
        cudaMalloc(&state.d_inputRight, band.fftSize * sizeof(float));
        cudaMalloc(&state.d_window, band.fftSize * sizeof(float));
        cudaMalloc(&state.d_spectrumLeft, (band.fftSize / 2 + 1) * sizeof(cufftComplex));
        cudaMalloc(&state.d_spectrumRight, (band.fftSize / 2 + 1) * sizeof(cufftComplex));
        
        // Copy window to GPU
        cudaMemcpyAsync(state.d_window, state.window.data(), 
                        band.fftSize * sizeof(float), cudaMemcpyHostToDevice, m_stream);
        
        // Create cuFFT plan with per-band stream
        if (cufftPlan1d(&state.plan, band.fftSize, CUFFT_R2C, 1) != CUFFT_SUCCESS) {
            std::cerr << "MultiResolutionFFT: Failed to create cuFFT plan for band " << i << "\n";
            shutdown();
            return false;
        }
        cufftSetStream(state.plan, state.stream);  // Use per-band stream
        state.planCreated = true;
        
        std::cout << "  Band " << i << ": " << band.minFreq << "-" << band.maxFreq 
                  << " Hz, FFT=" << band.fftSize << ", Hop=" << band.hopSize
                  << ", Bins=" << band.numBins << "\n";
    }
    
    m_effectiveFrameRate = static_cast<float>(sampleRate) / slowestHop;
    
    std::cout << "MultiResolutionFFT initialized:\n";
    std::cout << "  Total bins: " << m_totalBins << "\n";
    std::cout << "  Effective frame rate: " << m_effectiveFrameRate << " Hz\n";
    std::cout << "  Master band: " << m_masterBandIndex << "\n";
    
    cudaStreamSynchronize(m_stream);
    m_initialized = true;
    return true;
}

void MultiResolutionFFT::shutdown() {
    for (auto& state : m_bandStates) {
        // Sync and destroy per-band stream
        if (state.stream) {
            cudaStreamSynchronize(state.stream);
            cudaStreamDestroy(state.stream);
            state.stream = nullptr;
        }
        
        if (state.d_inputLeft) cudaFree(state.d_inputLeft);
        if (state.d_inputRight) cudaFree(state.d_inputRight);
        if (state.d_window) cudaFree(state.d_window);
        if (state.d_spectrumLeft) cudaFree(state.d_spectrumLeft);
        if (state.d_spectrumRight) cudaFree(state.d_spectrumRight);
        if (state.planCreated) cufftDestroy(state.plan);
        
        state.d_inputLeft = nullptr;
        state.d_inputRight = nullptr;
        state.d_window = nullptr;
        state.d_spectrumLeft = nullptr;
        state.d_spectrumRight = nullptr;
        state.planCreated = false;
    }
    
    m_bands.clear();
    m_bandStates.clear();
    m_initialized = false;
}

void MultiResolutionFFT::pushSamples(const float* left, const float* right, int numSamples) {
    if (!m_initialized) return;
    
    // Push samples to all bands
    for (size_t i = 0; i < m_bands.size(); ++i) {
        auto& band = m_bands[i];
        auto& state = m_bandStates[i];
        
        // Circular buffer write
        for (int s = 0; s < numSamples; ++s) {
            state.inputLeft[state.inputWritePos] = left[s];
            state.inputRight[state.inputWritePos] = right[s];
            state.inputWritePos = (state.inputWritePos + 1) % band.fftSize;
            band.samplesAccumulated++;
        }
        
        // Check if this band has enough samples for a frame
        if (band.samplesAccumulated >= band.hopSize) {
            processBand(static_cast<int>(i));
            band.samplesAccumulated -= band.hopSize;
            band.frameReady = true;
        }
    }
}

void MultiResolutionFFT::processBand(int bandIndex) {
    auto& band = m_bands[bandIndex];
    auto& state = m_bandStates[bandIndex];
    
    // Use pre-allocated buffers (avoid allocation in hot path)
    int readPos = (state.inputWritePos - band.fftSize + band.fftSize * 2) % band.fftSize;
    for (int i = 0; i < band.fftSize; ++i) {
        int idx = (readPos + i) % band.fftSize;
        state.contiguousLeft[i] = state.inputLeft[idx] * state.window[i];
        state.contiguousRight[i] = state.inputRight[idx] * state.window[i];
    }
    
    // Copy to GPU using per-band stream (async, no sync!)
    cudaMemcpyAsync(state.d_inputLeft, state.contiguousLeft.data(),
                    band.fftSize * sizeof(float), cudaMemcpyHostToDevice, state.stream);
    cudaMemcpyAsync(state.d_inputRight, state.contiguousRight.data(),
                    band.fftSize * sizeof(float), cudaMemcpyHostToDevice, state.stream);
    
    // Execute FFT (async on per-band stream)
    cufftExecR2C(state.plan, state.d_inputLeft, state.d_spectrumLeft);
    cufftExecR2C(state.plan, state.d_inputRight, state.d_spectrumRight);
    
    // Queue async copy of results back (don't sync here!)
    cudaMemcpyAsync(state.spectrumLeft.data(), state.d_spectrumLeft,
                    (band.fftSize / 2 + 1) * sizeof(cufftComplex), cudaMemcpyDeviceToHost, state.stream);
    cudaMemcpyAsync(state.spectrumRight.data(), state.d_spectrumRight,
                    (band.fftSize / 2 + 1) * sizeof(cufftComplex), cudaMemcpyDeviceToHost, state.stream);
    
    // Mark that results are pending (will be synced in getCombinedFrame)
    state.fftPending = true;
}

void MultiResolutionFFT::extractResults(int bandIndex) {
    auto& band = m_bands[bandIndex];
    auto& state = m_bandStates[bandIndex];
    
    if (!state.fftPending) return;
    
    // Now sync this band's stream and extract results
    cudaStreamSynchronize(state.stream);
    state.fftPending = false;
    
    // Extract magnitude and phase from pre-allocated spectrum buffers
    float normFactor = 2.0f / band.fftSize;
    for (int k = 0; k < band.fftSize / 2 + 1; ++k) {
        float re = state.spectrumLeft[k].x;
        float im = state.spectrumLeft[k].y;
        state.magnitudesLeft[k] = std::sqrt(re * re + im * im) * normFactor;
        state.phasesLeft[k] = std::atan2(im, re);
        
        re = state.spectrumRight[k].x;
        im = state.spectrumRight[k].y;
        state.magnitudesRight[k] = std::sqrt(re * re + im * im) * normFactor;
        state.phasesRight[k] = std::atan2(im, re);
    }
}

bool MultiResolutionFFT::isFrameReady() const {
    if (!m_initialized || m_bands.empty()) return false;
    
    // A combined frame is ready when the master band has a frame
    return m_bands[m_masterBandIndex].frameReady;
}

SpectralFrame MultiResolutionFFT::getCombinedFrame() {
    auto start = std::chrono::high_resolution_clock::now();
    
    // Sync all pending FFTs and extract results
    for (size_t i = 0; i < m_bands.size(); ++i) {
        extractResults(static_cast<int>(i));
    }
    
    SpectralFrame frame;
    frame.fftSize = 0;  // Combined, so this doesn't apply directly
    frame.sampleRate = m_sampleRate;
    frame.timestamp = 0;  // TODO: proper timestamp tracking
    
    frame.leftBins.resize(m_totalBins);
    frame.rightBins.resize(m_totalBins);
    
    int outIdx = 0;
    for (size_t i = 0; i < m_bands.size(); ++i) {
        auto& band = m_bands[i];
        auto& state = m_bandStates[i];
        
        float freqPerBin = static_cast<float>(m_sampleRate) / band.fftSize;
        int startBin = static_cast<int>(std::ceil(band.minFreq / freqPerBin));
        
        for (int b = 0; b < band.numBins; ++b) {
            int srcBin = startBin + b;
            
            frame.leftBins[outIdx].magnitude = state.magnitudesLeft[srcBin];
            frame.leftBins[outIdx].phase = state.phasesLeft[srcBin];
            frame.leftBins[outIdx].frequency = srcBin * freqPerBin;
            
            frame.rightBins[outIdx].magnitude = state.magnitudesRight[srcBin];
            frame.rightBins[outIdx].phase = state.phasesRight[srcBin];
            frame.rightBins[outIdx].frequency = srcBin * freqPerBin;
            
            outIdx++;
        }
        
        band.frameReady = false;
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    m_lastProcessTimeMs = std::chrono::duration<float, std::milli>(end - start).count();
    
    return frame;
}

const FrequencyBand* MultiResolutionFFT::getBand(int bandIndex) const {
    if (bandIndex < 0 || bandIndex >= static_cast<int>(m_bands.size())) {
        return nullptr;
    }
    return &m_bands[bandIndex];
}

} // namespace avrt
