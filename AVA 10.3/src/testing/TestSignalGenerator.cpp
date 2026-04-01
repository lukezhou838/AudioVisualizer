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
        case TestSignalType::Silence:
            return std::vector<float>(static_cast<size_t>(durationSeconds * m_sampleRate * 2), 0.0f);  // Stereo silence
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
        case TestSignalType::SawtoothWave:
            return generateSawtoothWave(durationSeconds, 440.0f, amplitude);
        case TestSignalType::TriangleWave:
            return generateTriangleWave(durationSeconds, 440.0f, amplitude);
        case TestSignalType::AMModulated:
            return generateAMModulated(durationSeconds, 1000.0f, 5.0f, 0.8f, amplitude);
        case TestSignalType::FMModulated:
            return generateFMModulated(durationSeconds, 440.0f, 110.0f, 3.0f, amplitude);
        case TestSignalType::HarmonicSeries:
            return generateHarmonicSeries(durationSeconds, 100.0f, 20, -3.0f, amplitude);
        case TestSignalType::MajorChord:
            return generateMajorChord(durationSeconds, 261.63f, amplitude);
        case TestSignalType::FormantVowel:
            return generateFormantVowel(durationSeconds, 120.0f, 0, amplitude);
        case TestSignalType::DrumPattern:
            return generateDrumPattern(durationSeconds, 120.0f, amplitude);
        case TestSignalType::BassLine:
            return generateBassLine(durationSeconds, 55.0f, amplitude);
        case TestSignalType::PadTexture:
            return generatePadTexture(durationSeconds, 220.0f, amplitude);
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

// ──────────────────────────────────────────────────────────────────────
// Complex waveform generators
// ──────────────────────────────────────────────────────────────────────

std::vector<float> TestSignalGenerator::generateSawtoothWave(float durationSeconds,
                                                              float frequency, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    // Band-limited sawtooth via additive synthesis (harmonics up to Nyquist)
    int maxHarmonic = static_cast<int>(m_sampleRate / (2.0f * frequency));
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / m_sampleRate;
        float sample = 0.0f;
        for (int h = 1; h <= maxHarmonic; ++h) {
            float sign = (h % 2 == 0) ? -1.0f : 1.0f;
            sample += sign * std::sin(2.0f * static_cast<float>(M_PI) * frequency * h * t) / h;
        }
        sample *= amplitude * 2.0f / static_cast<float>(M_PI);
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
    }
    return output;
}

std::vector<float> TestSignalGenerator::generateTriangleWave(float durationSeconds,
                                                              float frequency, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    int maxHarmonic = static_cast<int>(m_sampleRate / (2.0f * frequency));
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / m_sampleRate;
        float sample = 0.0f;
        for (int h = 0; h < (maxHarmonic + 1) / 2; ++h) {
            int n = 2 * h + 1; // odd harmonics only
            if (n * frequency > m_sampleRate / 2.0f) break;
            float sign = (h % 2 == 0) ? 1.0f : -1.0f;
            sample += sign * std::sin(2.0f * static_cast<float>(M_PI) * frequency * n * t) / (n * n);
        }
        sample *= amplitude * 8.0f / (static_cast<float>(M_PI) * static_cast<float>(M_PI));
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
    }
    return output;
}

std::vector<float> TestSignalGenerator::generateAMModulated(float durationSeconds,
                                                             float carrierFreq, float modFreq,
                                                             float modDepth, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / m_sampleRate;
        float mod = 1.0f + modDepth * std::sin(2.0f * static_cast<float>(M_PI) * modFreq * t);
        float sample = amplitude * mod * std::sin(2.0f * static_cast<float>(M_PI) * carrierFreq * t);
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
    }
    return output;
}

std::vector<float> TestSignalGenerator::generateFMModulated(float durationSeconds,
                                                             float carrierFreq, float modFreq,
                                                             float modIndex, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2);
    double phase = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / m_sampleRate;
        float modSig = modIndex * modFreq * std::sin(2.0f * static_cast<float>(M_PI) * modFreq * t);
        float freq = carrierFreq + modSig;
        float sample = amplitude * std::sin(static_cast<float>(phase));
        output[i * 2] = sample;
        output[i * 2 + 1] = sample;
        phase += 2.0 * M_PI * freq / m_sampleRate;
        if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
    }
    return output;
}

std::vector<float> TestSignalGenerator::generateHarmonicSeries(float durationSeconds,
                                                                float fundamental, int numHarmonics,
                                                                float rolloffDb, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    float nyquist = m_sampleRate / 2.0f;
    float totalAmp = 0.0f;
    // Pre-calculate amplitudes for normalization
    for (int h = 1; h <= numHarmonics; ++h) {
        if (fundamental * h > nyquist) break;
        totalAmp += std::pow(10.0f, rolloffDb * (h - 1) / 20.0f);
    }
    for (int h = 1; h <= numHarmonics; ++h) {
        float freq = fundamental * h;
        if (freq > nyquist) break;
        float hAmp = amplitude * std::pow(10.0f, rolloffDb * (h - 1) / 20.0f) / totalAmp;
        for (int i = 0; i < numSamples; ++i) {
            float t = static_cast<float>(i) / m_sampleRate;
            float s = hAmp * std::sin(2.0f * static_cast<float>(M_PI) * freq * t);
            output[i * 2] += s;
            output[i * 2 + 1] += s;
        }
    }
    return output;
}

std::vector<float> TestSignalGenerator::generateMajorChord(float durationSeconds,
                                                            float rootFreq, float amplitude) {
    // Root + major third (5:4) + perfect fifth (3:2)
    std::vector<float> freqs = { rootFreq, rootFreq * 5.0f / 4.0f, rootFreq * 3.0f / 2.0f };
    return generateMultiTone(durationSeconds, freqs, amplitude);
}

std::vector<float> TestSignalGenerator::generateFormantVowel(float durationSeconds,
                                                              float f0, int vowelIndex,
                                                              float amplitude) {
    // Formant frequencies for common vowels (F1, F2, F3)
    const float formants[][3] = {
        {730, 1090, 2440},   // /a/ as in "father"
        {270, 2290, 3010},   // /i/ as in "heed"
        {300, 870, 2240},    // /u/ as in "boot"
        {660, 1720, 2410},   // /e/ as in "head"
        {520, 1190, 2390},   // /o/ as in "hoard"
    };
    int vi = std::clamp(vowelIndex, 0, 4);
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    float nyquist = m_sampleRate / 2.0f;
    // Generate glottal pulse train (rich harmonics via sawtooth-like source)
    int maxH = static_cast<int>(nyquist / f0);
    for (int h = 1; h <= maxH; ++h) {
        float freq = f0 * h;
        if (freq > nyquist) break;
        // Apply formant envelope: sum of Gaussians centred on each formant
        float formantGain = 0.0f;
        for (int f = 0; f < 3; ++f) {
            float dist = (freq - formants[vi][f]) / (formants[vi][f] * 0.15f);
            formantGain += std::exp(-0.5f * dist * dist);
        }
        float hAmp = amplitude * formantGain / (h * 0.7f); // natural rolloff
        for (int i = 0; i < numSamples; ++i) {
            float t = static_cast<float>(i) / m_sampleRate;
            float s = hAmp * std::sin(2.0f * static_cast<float>(M_PI) * freq * t);
            output[i * 2] += s;
            output[i * 2 + 1] += s;
        }
    }
    return output;
}

std::vector<float> TestSignalGenerator::generateDrumPattern(float durationSeconds,
                                                             float bpm, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    float samplesPerBeat = 60.0f * m_sampleRate / bpm;
    int beatCount = static_cast<int>(durationSeconds * bpm / 60.0f);
    for (int b = 0; b <= beatCount; ++b) {
        int start = static_cast<int>(b * samplesPerBeat);
        bool isKick = (b % 4 == 0);
        bool isSnare = (b % 4 == 2);
        float decayLen = isKick ? 0.15f : 0.08f;
        float freq = isKick ? 55.0f : (isSnare ? 200.0f : 800.0f);
        int decaySamples = static_cast<int>(decayLen * m_sampleRate);
        for (int j = 0; j < decaySamples && (start + j) < numSamples; ++j) {
            float env = std::exp(-5.0f * j / decaySamples);
            float t = static_cast<float>(j) / m_sampleRate;
            float pitchDrop = isKick ? std::exp(-10.0f * t) : 1.0f;
            float s = amplitude * env * std::sin(2.0f * static_cast<float>(M_PI) * freq * pitchDrop * t);
            if (isSnare || (!isKick && !isSnare)) {
                s += amplitude * 0.3f * env * m_uniformDist(m_rng); // noise component
            }
            output[(start + j) * 2] += s;
            output[(start + j) * 2 + 1] += s;
        }
    }
    return output;
}

std::vector<float> TestSignalGenerator::generateBassLine(float durationSeconds,
                                                          float baseFreq, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    // Simple bass pattern: root, fifth, octave, fifth (repeating)
    float notes[] = { 1.0f, 1.5f, 2.0f, 1.5f };
    float noteLen = 0.5f; // seconds per note
    int noteSamples = static_cast<int>(noteLen * m_sampleRate);
    for (int i = 0; i < numSamples; ++i) {
        int noteIdx = (i / noteSamples) % 4;
        float freq = baseFreq * notes[noteIdx];
        float t = static_cast<float>(i) / m_sampleRate;
        float localT = static_cast<float>(i % noteSamples) / noteSamples;
        float env = (localT < 0.05f) ? (localT / 0.05f) : std::exp(-2.0f * (localT - 0.05f));
        // Add some harmonics for richness
        float s = amplitude * env * (
            0.6f * std::sin(2.0f * static_cast<float>(M_PI) * freq * t) +
            0.25f * std::sin(2.0f * static_cast<float>(M_PI) * freq * 2.0f * t) +
            0.15f * std::sin(2.0f * static_cast<float>(M_PI) * freq * 3.0f * t)
        );
        output[i * 2] = s;
        output[i * 2 + 1] = s;
    }
    return output;
}

std::vector<float> TestSignalGenerator::generatePadTexture(float durationSeconds,
                                                            float baseFreq, float amplitude) {
    int numSamples = static_cast<int>(durationSeconds * m_sampleRate);
    std::vector<float> output(numSamples * 2, 0.0f);
    // Slow-evolving pad: multiple detuned oscillators with slow LFO modulation
    float freqs[] = { baseFreq, baseFreq * 1.005f, baseFreq * 2.0f, baseFreq * 2.995f, baseFreq * 4.01f };
    float lfoRates[] = { 0.1f, 0.13f, 0.07f, 0.11f, 0.09f };
    int nOsc = 5;
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / m_sampleRate;
        float sampleL = 0.0f, sampleR = 0.0f;
        for (int o = 0; o < nOsc; ++o) {
            float lfo = 0.5f + 0.5f * std::sin(2.0f * static_cast<float>(M_PI) * lfoRates[o] * t);
            float s = amplitude / nOsc * lfo * std::sin(2.0f * static_cast<float>(M_PI) * freqs[o] * t);
            float pan = 0.5f + 0.3f * std::sin(2.0f * static_cast<float>(M_PI) * lfoRates[o] * 0.3f * t);
            sampleL += s * (1.0f - pan);
            sampleR += s * pan;
        }
        output[i * 2] = sampleL;
        output[i * 2 + 1] = sampleR;
    }
    return output;
}

} // namespace avrt
