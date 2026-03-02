#include "TestSignalGenerator.h"
#include <cmath>
#include <algorithm>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace avrt {

TestSignalGenerator::TestSignalGenerator(int sampleRate)
    : m_sampleRate(sampleRate)
    , m_rng(std::random_device{}())
    , m_uniformDist(-1.0f, 1.0f)
    , m_pinkRows(16, 0.0f)
{
}

std::vector<float> TestSignalGenerator::generate(TestSignalType type, float durationSeconds,
                                                 float amplitude) {
    switch (type) {
        case TestSignalType::SineSweep:
            return generateSineSweep(durationSeconds, 20.0f, 20000.0f, amplitude);
        case TestSignalType::Impulse:
            return generateImpulse(durationSeconds, amplitude);
        case TestSignalType::PinkNoise:
            return generatePinkNoise(durationSeconds, amplitude);
        case TestSignalType::WhiteNoise:
            return generateWhiteNoise(durationSeconds, amplitude);
        case TestSignalType::SineWave440:
            return generateSineWave(durationSeconds, 440.0f, amplitude);
        case TestSignalType::SquareWave440:
            return generateSquareWave(durationSeconds, 440.0f, amplitude);
        case TestSignalType::MultiTone:
            return generateMultiTone(durationSeconds, {100.0f, 440.0f, 1000.0f, 4000.0f, 10000.0f}, amplitude);
        case TestSignalType::Transient:
            return generateTransientTest(durationSeconds, 4, amplitude);
        case TestSignalType::StereoTest:
            return generateStereoTest(durationSeconds, amplitude);
        default:
            return generateSineWave(durationSeconds, 440.0f, amplitude);
    }
}

std::vector<float> TestSignalGenerator::generateSineSweep(float durationSeconds, 
                                                          float startFreq, float endFreq,
                                                          float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2); // Stereo
    
    // Logarithmic sweep
    float logStart = std::log(startFreq);
    float logEnd = std::log(endFreq);
    double phase = 0.0;
    
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / numSamples;
        float logFreq = logStart + t * (logEnd - logStart);
        float freq = std::exp(logFreq);
        
        float sample = amplitude * std::sin(static_cast<float>(phase));
        
        // Stereo (same on both channels)
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
        
        phase += 2.0 * M_PI * freq / m_sampleRate;
        if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generateImpulse(float durationSeconds, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    
    // Single impulse at start
    if (numSamples > 0) {
        output[0] = amplitude;
        output[1] = amplitude;
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generatePinkNoise(float durationSeconds, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    
    // Voss-McCartney pink noise algorithm
    const int numRows = 16;
    std::fill(m_pinkRows.begin(), m_pinkRows.end(), 0.0f);
    m_pinkIndex = 0;
    m_pinkRunningSum = 0.0f;
    
    for (int i = 0; i < numSamples; ++i) {
        int lastIndex = m_pinkIndex;
        m_pinkIndex++;
        if (m_pinkIndex >= (1 << numRows)) m_pinkIndex = 0;
        
        int changed = lastIndex ^ m_pinkIndex;
        for (int j = 0; j < numRows; ++j) {
            if (changed & (1 << j)) {
                m_pinkRunningSum -= m_pinkRows[j];
                m_pinkRows[j] = m_uniformDist(m_rng);
                m_pinkRunningSum += m_pinkRows[j];
            }
        }
        
        float white = m_uniformDist(m_rng);
        float pink = (m_pinkRunningSum + white) / (numRows + 1);
        float sample = amplitude * pink;
        
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generateWhiteNoise(float durationSeconds, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    
    for (int i = 0; i < numSamples; ++i) {
        float sample = amplitude * m_uniformDist(m_rng);
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generateSineWave(float durationSeconds, 
                                                         float frequency, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / m_sampleRate;
        float sample = amplitude * std::sin(2.0f * static_cast<float>(M_PI) * frequency * t);
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generateSquareWave(float durationSeconds,
                                                           float frequency, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    
    float period = m_sampleRate / frequency;
    
    for (int i = 0; i < numSamples; ++i) {
        float phaseInPeriod = std::fmod(static_cast<float>(i), period) / period;
        float sample = (phaseInPeriod < 0.5f) ? amplitude : -amplitude;
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generateMultiTone(float durationSeconds,
                                                          const std::vector<float>& frequencies,
                                                          float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    
    float ampPerTone = amplitude / frequencies.size();
    
    for (float freq : frequencies) {
        for (int i = 0; i < numSamples; ++i) {
            float t = static_cast<float>(i) / m_sampleRate;
            float sample = ampPerTone * std::sin(2.0f * static_cast<float>(M_PI) * freq * t);
            output[i * 2] += sample;
            output[i * 2 + 1] += sample;
        }
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generateTransientTest(float durationSeconds,
                                                              int clicksPerSecond,
                                                              float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    
    int samplesPerClick = m_sampleRate / clicksPerSecond;
    int clickDuration = std::min(10, samplesPerClick / 10); // Very short click
    
    for (int i = 0; i < numSamples; i += samplesPerClick) {
        for (int j = 0; j < clickDuration && (i + j) < numSamples; ++j) {
            float env = 1.0f - static_cast<float>(j) / clickDuration;
            output[(i + j) * 2] = amplitude * env;
            output[(i + j) * 2 + 1] = amplitude * env;
        }
    }
    
    return output;
}

std::vector<float> TestSignalGenerator::generateStereoTest(float durationSeconds, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    
    // First half: left only (440Hz), second half: right only (880Hz)
    int halfPoint = numSamples / 2;
    
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / m_sampleRate;
        
        if (i < halfPoint) {
            // Left channel only
            output[i * 2] = amplitude * std::sin(2.0f * static_cast<float>(M_PI) * 440.0f * t);
            output[i * 2 + 1] = 0.0f;
        } else {
            // Right channel only
            output[i * 2] = 0.0f;
            output[i * 2 + 1] = amplitude * std::sin(2.0f * static_cast<float>(M_PI) * 880.0f * t);
        }
    }
    
    return output;
}

} // namespace avrt
