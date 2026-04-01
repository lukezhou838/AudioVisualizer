#pragma once

#include "Types.h"
#include <vector>
#include <memory>
#include <cuda_runtime.h>
#include <cufft.h>

namespace avrt {

/**
 * MultiResolutionFFT - Performs FFT analysis at multiple resolutions for
 * optimal frequency/time tradeoff across the spectrum.
 * 
 * Key concept:
 * - Low frequencies need long windows for good frequency resolution
 * - High frequencies need short windows for good time resolution
 * - By using different FFT sizes for different frequency bands, we get
 *   the best of both worlds
 * 
 * Configuration example:
 *   Band 0: 0-500 Hz    - 8192 samples (high frequency resolution for bass)
 *   Band 1: 500-2000 Hz - 4096 samples (balanced resolution for mids)
 *   Band 2: 2000-8000 Hz - 2048 samples (good time resolution for highs)
 *   Band 3: 8000+ Hz    - 1024 samples (fastest response for transients)
 * 
 * Usage:
 *   MultiResolutionFFT mrfft;
 *   mrfft.addBand(0, 500, 8192, 2048);      // Low band
 *   mrfft.addBand(500, 2000, 4096, 1024);   // Mid band
 *   mrfft.addBand(2000, 8000, 2048, 512);   // High band
 *   mrfft.addBand(8000, 20000, 1024, 256);  // Very high band
 *   mrfft.initialize(sampleRate);
 *   
 *   // Push samples (all bands process in parallel)
 *   mrfft.pushSamples(left, right, numSamples);
 *   
 *   // Get combined result
 *   if (mrfft.isFrameReady()) {
 *       auto frame = mrfft.getCombinedFrame();
 *   }
 */

struct FrequencyBand {
    float minFreq;          // Lower frequency bound (Hz)
    float maxFreq;          // Upper frequency bound (Hz)
    int fftSize;            // FFT size for this band
    int hopSize;            // Hop size for this band
    int firstBin;           // First bin index in combined output
    int numBins;            // Number of bins in this band
    
    // Runtime state
    int samplesAccumulated = 0;
    bool frameReady = false;
};

class MultiResolutionFFT {
public:
    MultiResolutionFFT();
    ~MultiResolutionFFT();
    
    /**
     * Add a frequency band with specific FFT parameters.
     * Bands should be added in frequency order (low to high).
     * 
     * @param minFreq Lower frequency bound in Hz
     * @param maxFreq Upper frequency bound in Hz
     * @param fftSize FFT size for this band
     * @param hopSize Hop size for this band
     * @return Band index, or -1 if failed
     */
    int addBand(float minFreq, float maxFreq, int fftSize, int hopSize);
    
    /**
     * Initialize after all bands have been added.
     * @param sampleRate Audio sample rate
     * @return true if initialization succeeded
     */
    bool initialize(int sampleRate);
    
    /**
     * Shut down and release resources.
     */
    void shutdown();
    
    /**
     * Push stereo samples for multi-resolution analysis.
     * Each band accumulates samples independently.
     * 
     * @param left Left channel samples
     * @param right Right channel samples  
     * @param numSamples Number of samples
     */
    void pushSamples(const float* left, const float* right, int numSamples);
    
    /**
     * Check if all bands have a frame ready (can produce combined output).
     * Note: Different bands have different frame rates, so we synchronize
     * by waiting for the slowest band (largest FFT / smallest hop).
     * 
     * @return true if a combined frame is ready
     */
    bool isFrameReady() const;
    
    /**
     * Get the combined multi-resolution spectral frame.
     * This merges all bands into a single frame with optimal resolution
     * throughout the spectrum.
     * 
     * @return Combined spectral frame
     */
    SpectralFrame getCombinedFrame();
    
    /**
     * Get the total number of frequency bins in the combined output.
     * @return Total bin count across all bands
     */
    int getTotalBins() const { return m_totalBins; }
    
    /**
     * Get the effective frame rate (determined by slowest band).
     * @return Frame rate in Hz
     */
    float getEffectiveFrameRate() const { return m_effectiveFrameRate; }
    
    /**
     * Get band information.
     * @param bandIndex Band index
     * @return Band configuration, or nullptr if invalid index
     */
    const FrequencyBand* getBand(int bandIndex) const;
    
    /**
     * Get number of configured bands.
     * @return Number of bands
     */
    int getNumBands() const { return static_cast<int>(m_bands.size()); }
    
    /**
     * Get the last processing time in milliseconds.
     * This is the time taken by getCombinedFrame() including GPU sync.
     * @return Processing time in ms
     */
    float getLastProcessTimeMs() const { return m_lastProcessTimeMs; }

private:
    // Per-band FFT state
    struct BandState {
        // Input buffers
        std::vector<float> inputLeft;
        std::vector<float> inputRight;
        int inputWritePos = 0;
        
        // Output buffers (CPU-side results)
        std::vector<float> magnitudesLeft;
        std::vector<float> magnitudesRight;
        std::vector<float> phasesLeft;
        std::vector<float> phasesRight;
        
        // Pre-allocated temporary buffers (avoid allocations in hot path)
        std::vector<float> contiguousLeft;
        std::vector<float> contiguousRight;
        std::vector<cufftComplex> spectrumLeft;
        std::vector<cufftComplex> spectrumRight;
        
        // GPU buffers
        float* d_inputLeft = nullptr;
        float* d_inputRight = nullptr;
        float* d_window = nullptr;
        cufftComplex* d_spectrumLeft = nullptr;
        cufftComplex* d_spectrumRight = nullptr;
        
        // cuFFT plan
        cufftHandle plan;
        bool planCreated = false;
        
        // Per-band CUDA stream for parallel execution
        cudaStream_t stream = nullptr;
        
        // Window function
        std::vector<float> window;
        
        // Async state tracking
        bool fftPending = false;  // GPU work submitted but not synced
    };
    
    // Generate window function for a band
    void generateWindow(BandState& state, int size);
    
    // Process FFT for a specific band
    void processBand(int bandIndex);
    
    // Bands configuration
    std::vector<FrequencyBand> m_bands;
    std::vector<BandState> m_bandStates;
    
    // Combined output parameters
    int m_sampleRate = 48000;
    int m_totalBins = 0;
    float m_effectiveFrameRate = 0.0f;
    
    // Synchronization
    int m_masterBandIndex = 0;  // Band that determines frame timing
    
    // CUDA stream (shared for initialization only)
    cudaStream_t m_stream;
    
    // Timing
    float m_lastProcessTimeMs = 0.0f;
    
    bool m_initialized = false;
    
    // Extract magnitudes from GPU results (called lazily)
    void extractResults(int bandIndex);
};

} // namespace avrt
