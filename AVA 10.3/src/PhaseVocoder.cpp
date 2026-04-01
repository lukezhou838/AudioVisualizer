#include "PhaseVocoder.h"
#include <cstring>
#include <algorithm>

namespace avrt {

// Constants
constexpr float TWO_PI = 6.283185307179586f;
constexpr float PI = 3.141592653589793f;

// Destructor — free GPU resources if active
PhaseVocoder::~PhaseVocoder() {
    shutdownGPU();
}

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
    m_analyzedPhases.resize(m_numBins, 0.0f);
    m_prevMagnitudes.resize(m_numBins, 0.0f);
    m_transientness.resize(m_numBins, 0.0f);
    m_verticalPhaseDeltas.resize(m_numBins, 0.0f);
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
    // Zero GPU persistent buffers when resetting (keeps GPU mode; just clears history)
    if (m_gpuImpl)
        resetGPUBuffers();
    std::fill(m_prevPhases.begin(), m_prevPhases.end(), 0.0f);
    std::fill(m_unwrappedPhases.begin(), m_unwrappedPhases.end(), 0.0f);
    std::fill(m_analyzedPhases.begin(), m_analyzedPhases.end(), 0.0f);
    std::fill(m_prevMagnitudes.begin(), m_prevMagnitudes.end(), 0.0f);
    std::fill(m_transientness.begin(), m_transientness.end(), 0.0f);
    std::fill(m_verticalPhaseDeltas.begin(), m_verticalPhaseDeltas.end(), 0.0f);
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
    analyzePhasesGPU(magnitudes, phases, numBins);
}

void PhaseVocoder::synthesizePhases(const float* magnitudes, const float* instFrequencies, int numBins) {
    if (!m_initialized || numBins != m_numBins) return;
    synthesizePhasesGPU(magnitudes, instFrequencies, numBins);
}

} // namespace avrt
