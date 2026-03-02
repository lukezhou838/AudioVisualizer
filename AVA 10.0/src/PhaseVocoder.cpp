#include "PhaseVocoder.h"
#include <cstring>
#include <algorithm>

namespace avrt {

// Constants
constexpr float TWO_PI = 6.283185307179586f;
constexpr float PI = 3.141592653589793f;

float PhaseVocoder::wrapPhase(float phase) {
    // Wrap phase to [-π, π]
    while (phase > PI) phase -= TWO_PI;
    while (phase < -PI) phase += TWO_PI;
    return phase;
}

float PhaseVocoder::unwrapPhase(float phase, float prevPhase) {
    // Compute phase difference and unwrap
    float delta = phase - prevPhase;
    delta = wrapPhase(delta);
    return prevPhase + delta;
}

bool PhaseVocoder::initialize(int fftSize, int hopSize, int sampleRate) {
    m_fftSize = fftSize;
    m_hopSize = hopSize;
    m_sampleRate = sampleRate;
    m_numBins = fftSize / 2 + 1;
    
    // Frequency resolution: sample rate / FFT size
    m_freqPerBin = static_cast<float>(sampleRate) / fftSize;
    
    // Base phase advance per hop for bin 0 would be 0, for bin k it's:
    // 2π * k * hopSize / fftSize
    m_phaseAdvanceBase = TWO_PI * static_cast<float>(hopSize) / fftSize;
    
    // Allocate buffers
    m_prevPhases.resize(m_numBins, 0.0f);
    m_unwrappedPhases.resize(m_numBins, 0.0f);
    m_instFrequencies.resize(m_numBins, 0.0f);
    m_synthPhaseAccum.resize(m_numBins, 0.0f);
    m_synthPhases.resize(m_numBins, 0.0f);
    
    // Initialize bin frequencies
    for (int k = 0; k < m_numBins; ++k) {
        m_instFrequencies[k] = getBinFrequency(k);
    }
    
    m_initialized = true;
    m_firstFrame = true;
    
    return true;
}

void PhaseVocoder::reset() {
    std::fill(m_prevPhases.begin(), m_prevPhases.end(), 0.0f);
    std::fill(m_unwrappedPhases.begin(), m_unwrappedPhases.end(), 0.0f);
    std::fill(m_synthPhaseAccum.begin(), m_synthPhaseAccum.end(), 0.0f);
    for (int k = 0; k < m_numBins; ++k) {
        m_instFrequencies[k] = getBinFrequency(k);
    }
    m_firstFrame = true;
}

float PhaseVocoder::getExpectedPhaseAdvance(int binIndex) const {
    // Expected phase advance for a pure tone at bin center frequency
    // Δφ_expected = 2π * k * hopSize / fftSize
    return m_phaseAdvanceBase * binIndex;
}

float PhaseVocoder::getBinFrequency(int binIndex) const {
    // Center frequency of bin k = k * sampleRate / fftSize
    return binIndex * m_freqPerBin;
}

void PhaseVocoder::analyzePhases(const float* magnitudes, const float* phases, int numBins) {
    if (!m_initialized || numBins != m_numBins) return;
    
    for (int k = 0; k < m_numBins; ++k) {
        float currentPhase = phases[k];
        
        if (m_firstFrame) {
            // First frame: just store phases
            m_unwrappedPhases[k] = currentPhase;
            m_instFrequencies[k] = getBinFrequency(k);
        } else {
            // Compute phase difference from previous frame
            float expectedAdvance = getExpectedPhaseAdvance(k);
            float phaseDiff = currentPhase - m_prevPhases[k];
            
            // Wrap the difference to [-π, π]
            phaseDiff = wrapPhase(phaseDiff);
            
            // Phase deviation from expected advance = instantaneous frequency deviation
            float phaseDeviation = phaseDiff - expectedAdvance;
            phaseDeviation = wrapPhase(phaseDeviation);
            
            // Compute instantaneous frequency
            // f_inst = binFreq + (phaseDeviation * sampleRate) / (2π * hopSize)
            float freqDeviation = (phaseDeviation * m_sampleRate) / (TWO_PI * m_hopSize);
            m_instFrequencies[k] = getBinFrequency(k) + freqDeviation;
            
            // Unwrap phase for continuous tracking
            m_unwrappedPhases[k] = unwrapPhase(currentPhase, m_prevPhases[k]);
        }
        
        // Store current phase for next frame
        m_prevPhases[k] = currentPhase;
    }
    
    m_firstFrame = false;
}

void PhaseVocoder::synthesizePhases(const float* magnitudes, const float* instFrequencies, int numBins) {
    if (!m_initialized || numBins != m_numBins) return;
    
    for (int k = 0; k < m_numBins; ++k) {
        // Compute phase advance from instantaneous frequency
        // Δφ = 2π * f_inst * hopSize / sampleRate
        float phaseAdvance = TWO_PI * instFrequencies[k] * m_hopSize / m_sampleRate;
        
        // Accumulate phase
        m_synthPhaseAccum[k] += phaseAdvance;
        
        // Wrap to [-π, π] for output
        m_synthPhases[k] = wrapPhase(m_synthPhaseAccum[k]);
        
        // Prevent accumulator overflow by periodic wrapping
        if (std::abs(m_synthPhaseAccum[k]) > 1000.0f * TWO_PI) {
            m_synthPhaseAccum[k] = wrapPhase(m_synthPhaseAccum[k]);
        }
    }
}

} // namespace avrt
