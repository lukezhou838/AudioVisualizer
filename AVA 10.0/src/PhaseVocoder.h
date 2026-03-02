#pragma once

#include "Types.h"
#include <vector>
#include <cmath>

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
class PhaseVocoder {
public:
    PhaseVocoder() = default;
    ~PhaseVocoder() = default;
    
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

private:
    // Unwrap phase to continuous range
    static float unwrapPhase(float phase, float prevPhase);
    
    // Wrap phase to [-π, π]
    static float wrapPhase(float phase);
    
    // FFT parameters
    int m_fftSize = 4096;
    int m_hopSize = 1024;
    int m_sampleRate = 44100;
    int m_numBins = 2049;
    
    // Frequency resolution
    float m_freqPerBin = 0.0f;      // Hz per bin
    float m_phaseAdvanceBase = 0.0f; // Base phase advance per hop
    
    // Phase tracking buffers
    std::vector<float> m_prevPhases;        // Phases from previous frame
    std::vector<float> m_unwrappedPhases;   // Unwrapped (continuous) phases
    std::vector<float> m_instFrequencies;   // Instantaneous frequencies (Hz)
    
    // Synthesis buffers
    std::vector<float> m_synthPhaseAccum;   // Accumulated synthesis phases
    std::vector<float> m_synthPhases;       // Output synthesis phases (wrapped)
    
    bool m_initialized = false;
    bool m_firstFrame = true;
};

} // namespace avrt
