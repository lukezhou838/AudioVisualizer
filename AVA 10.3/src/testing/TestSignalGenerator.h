#pragma once

#include "Types.h"
#include <vector>
#include <cstdint>
#include <random>

namespace avrt {

/**
 * Generates test signals for audio quality testing.
 * All outputs are stereo interleaved (L,R,L,R,...).
 */
class TestSignalGenerator {
public:
    TestSignalGenerator(int sampleRate = 48000);
    
    // Generate test signals (stereo interleaved)
    std::vector<float> generate(TestSignalType type, float durationSeconds, 
                                float amplitude = 0.5f);
    
    // Specific signal generators
    std::vector<float> generateSineSweep(float durationSeconds, float startFreq, 
                                         float endFreq, float amplitude);
    std::vector<float> generateImpulse(float durationSeconds, float amplitude);
    std::vector<float> generatePinkNoise(float durationSeconds, float amplitude);
    std::vector<float> generateWhiteNoise(float durationSeconds, float amplitude);
    std::vector<float> generateSineWave(float durationSeconds, float frequency, 
                                        float amplitude);
    std::vector<float> generateSquareWave(float durationSeconds, float frequency, 
                                          float amplitude);
    std::vector<float> generateMultiTone(float durationSeconds, 
                                         const std::vector<float>& frequencies,
                                         float amplitude);
    std::vector<float> generateTransientTest(float durationSeconds, int clicksPerSecond,
                                             float amplitude);
    std::vector<float> generateStereoTest(float durationSeconds, float amplitude);
    
    // Complex waveform generators
    std::vector<float> generateSawtoothWave(float durationSeconds, float frequency, float amplitude);
    std::vector<float> generateTriangleWave(float durationSeconds, float frequency, float amplitude);
    std::vector<float> generateAMModulated(float durationSeconds, float carrierFreq,
                                            float modFreq, float modDepth, float amplitude);
    std::vector<float> generateFMModulated(float durationSeconds, float carrierFreq,
                                            float modFreq, float modIndex, float amplitude);
    std::vector<float> generateHarmonicSeries(float durationSeconds, float fundamental,
                                               int numHarmonics, float rolloffDb, float amplitude);
    std::vector<float> generateMajorChord(float durationSeconds, float rootFreq, float amplitude);
    std::vector<float> generateFormantVowel(float durationSeconds, float f0, int vowelIndex, float amplitude);
    std::vector<float> generateDrumPattern(float durationSeconds, float bpm, float amplitude);
    std::vector<float> generateBassLine(float durationSeconds, float baseFreq, float amplitude);
    std::vector<float> generatePadTexture(float durationSeconds, float baseFreq, float amplitude);
    
    // Get sample rate
    int getSampleRate() const { return m_sampleRate; }

private:
    int m_sampleRate;
    std::mt19937 m_rng;
    std::uniform_real_distribution<float> m_uniformDist;
    
    // Pink noise state (Voss-McCartney algorithm)
    std::vector<float> m_pinkRows;
    int m_pinkIndex = 0;
    float m_pinkRunningSum = 0.0f;
};

} // namespace avrt
