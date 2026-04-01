#pragma once

#include "Types.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace avrt {

/**
 * PhaseVocoder - Implements proper phase vocoding for audio time-stretching and
 * pitch-shifting with phase coherence.
 * 
 * Key concepts:
 * - Phase unwrapping: Converting [-π, π] phases to continuous phases
 * - Instantaneous frequency: Measuring actual frequency from phase derivatives
 * - Phase accumulation: Smooth phase synthesis for artifact-free reconstruction
 * 
 * Usage:
 *   PhaseVocoder pv;
 *   pv.initialize(fftSize, hopSize, sampleRate);
 *   
 *   // During analysis:
 *   pv.analyzePhases(currentMagnitudes, currentPhases, numBins);
 *   auto instFreqs = pv.getInstantaneousFrequencies();
 *   
 *   // During synthesis:
 *   pv.synthesizePhases(magnitudes, instFreqs, numBins);
 *   auto synthPhases = pv.getSynthesizedPhases();
 */
/// Forward declaration — full definition lives in PhaseVocoderGPU.cu
struct PhaseVocoderGPUImpl;

class PhaseVocoder {
public:
    PhaseVocoder() = default;
    ~PhaseVocoder();  // defined in PhaseVocoder.cpp; calls shutdownGPU()
    
    /**
     * Initialize the phase vocoder for a given FFT configuration.
     * @param fftSize FFT window size
     * @param hopSize Hop size between windows
     * @param sampleRate Audio sample rate
     * @return true if initialization succeeded
     */
    bool initialize(int fftSize, int hopSize, int sampleRate);
    
    /**
     * Process phases during analysis to compute instantaneous frequencies.
     * This tracks phase continuity and computes the actual frequency of each bin.
     * 
     * @param magnitudes Current frame magnitudes
     * @param phases Current frame phases (wrapped, [-π, π])
     * @param numBins Number of frequency bins
     */
    void analyzePhases(const float* magnitudes, const float* phases, int numBins);
    
    /**
     * Get the computed instantaneous frequencies from the last analysis.
     * @return Vector of instantaneous frequencies in Hz for each bin
     */
    const std::vector<float>& getInstantaneousFrequencies() const { return m_instFrequencies; }
    
    /**
     * Get the unwrapped phases from the last analysis.
     * @return Vector of unwrapped (continuous) phases
     */
    const std::vector<float>& getUnwrappedPhases() const { return m_unwrappedPhases; }
    
    /**
     * Synthesize phases for reconstruction using phase accumulation.
     * This generates smooth phase transitions for artifact-free synthesis.
     * 
     * @param magnitudes Magnitudes to synthesize (may be modified)
     * @param instFrequencies Instantaneous frequencies (from analysis or modified)
     * @param numBins Number of frequency bins
     */
    void synthesizePhases(const float* magnitudes, const float* instFrequencies, int numBins);
    
    /**
     * Get the synthesized phases for IFFT.
     * @return Vector of synthesized phases in [-π, π]
     */
    const std::vector<float>& getSynthesizedPhases() const { return m_synthPhases; }

    void setHybridBlendFactor(float factor) {
        m_hybridBlendFactor = std::clamp(factor, 0.0f, 1.0f);
    }
    
    /**
     * Reset the phase vocoder state (clears phase history).
     * Call this when starting a new audio stream.
     */
    void reset();
    
    /**
     * Get expected phase advance per hop for a given bin.
     * This is the phase advance expected for a pure sinusoid at bin frequency.
     * @param binIndex Frequency bin index
     * @return Expected phase advance in radians
     */
    float getExpectedPhaseAdvance(int binIndex) const;
    
    /**
     * Get bin center frequency.
     * @param binIndex Frequency bin index
     * @return Center frequency of the bin in Hz
     */
    float getBinFrequency(int binIndex) const;

    /**
     * Enable automatic per-bin blend factor derived from frequency.
     * When true, hybridBlendFactor is ignored and each bin gets blend =
     * sqrt(freq / Nyquist), so bass bins use horizontal (temporal) phase
     * continuity while high-frequency bins use vertical (spectral) phase.
     * This is the optimal mode when Multi-Resolution FFT is active.
     */
    void setAdaptiveBlend(bool enable) { m_adaptiveBlend = enable; }
    bool isAdaptiveBlend() const { return m_adaptiveBlend; }

    // ---- GPU Phase Vocoder API ----
    /// Allocate device buffers and switch to GPU mode.
    /// Must be called after initialize(). Safe to call multiple times.
    bool initializeGPU();
    /// Free all device buffers.
    void shutdownGPU();
    bool isGPUMode() const { return m_gpuMode; }

private:
    // GPU dispatch helpers (defined in PhaseVocoderGPU.cu)
    void analyzePhasesGPU(const float* mags, const float* phases, int numBins);
    void synthesizePhasesGPU(const float* mags, const float* instFreqs, int numBins);
    void resetGPUBuffers();  // Zeros persistent GPU buffers without deallocating
    // Unwrap phase to continuous range
    static float unwrapPhase(float phase, float prevPhase);
    
    // Wrap phase to [-π, π]
    static float wrapPhase(float phase);
    
    // FFT parameters
    int m_fftSize = 4096;
    int m_hopSize = 1024;
    int m_sampleRate = 48000;
    int m_numBins = 2049;
    
    // Frequency resolution
    float m_freqPerBin = 0.0f;      // Hz per bin
    float m_phaseAdvanceBase = 0.0f; // Base phase advance per hop
    
    // Phase tracking buffers
    std::vector<float> m_prevPhases;        // Phases from previous frame
    std::vector<float> m_unwrappedPhases;   // Unwrapped (continuous) phases
    std::vector<float> m_instFrequencies;   // Instantaneous frequencies (Hz)
    std::vector<float> m_analyzedPhases;    // Current analyzed phases
    std::vector<float> m_prevMagnitudes;    // Previous magnitudes for transient detection
    std::vector<float> m_transientness;     // 0..1 transient strength
    std::vector<float> m_verticalPhaseDeltas; // Vertical phase prediction deltas
    
    // Synthesis buffers
    std::vector<float> m_synthPhaseAccum;   // Accumulated synthesis phases
    std::vector<float> m_synthPhases;       // Output synthesis phases (wrapped)

    float m_hybridBlendFactor = 0.5f;
    bool m_adaptiveBlend = false;  // Auto per-bin blend (sqrt freq/Nyquist)

    // GPU state (opaque pointer; cast to PhaseVocoderGPUImpl* in .cu file)
    void* m_gpuImpl = nullptr;
    bool  m_gpuMode = false;

    bool m_initialized = false;
    bool m_firstFrame = true;
};

} // namespace avrt
