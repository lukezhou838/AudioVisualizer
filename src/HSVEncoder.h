#pragma once

// HSV Encoder utilities - compatible with CLI tool
// This ensures identical encoding between VST and CLI

#include <cmath>
#include <algorithm>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace HSVEncoder
{
    // Frequency range (matches CLI tool)
    constexpr float MIN_FREQ = 20.0f;
    constexpr float MAX_FREQ = 20000.0f;
    constexpr float DB_RANGE = 80.0f;  // -80dB to 0dB
    
    // Frequency to Hue (log scale 20Hz-20kHz -> 0-1)
    inline float frequencyToHue(float freq)
    {
        freq = std::clamp(freq, MIN_FREQ, MAX_FREQ);
        float logMin = std::log10(MIN_FREQ);
        float logMax = std::log10(MAX_FREQ);
        float logFreq = std::log10(freq);
        return (logFreq - logMin) / (logMax - logMin);
    }
    
    // Hue to Frequency
    inline float hueToFrequency(float hue)
    {
        hue = std::clamp(hue, 0.0f, 1.0f);
        float logMin = std::log10(MIN_FREQ);
        float logMax = std::log10(MAX_FREQ);
        float logFreq = logMin + hue * (logMax - logMin);
        return std::pow(10.0f, logFreq);
    }
    
    // Phase to Saturation (-π to +π -> 0 to 1)
    inline float phaseToSaturation(float phase)
    {
        return std::clamp((phase + static_cast<float>(M_PI)) / (2.0f * static_cast<float>(M_PI)), 0.0f, 1.0f);
    }
    
    // Saturation to Phase (0 to 1 -> -π to +π)
    inline float saturationToPhase(float saturation)
    {
        return std::clamp(saturation, 0.0f, 1.0f) * 2.0f * static_cast<float>(M_PI) - static_cast<float>(M_PI);
    }
    
    // Amplitude to Value (dB scale, -80dB to 0dB -> 0 to 1)
    inline float amplitudeToValue(float amplitude)
    {
        if (amplitude < 1e-10f) return 0.0f;
        float db = 20.0f * std::log10(amplitude);
        return std::clamp((db + DB_RANGE) / DB_RANGE, 0.0f, 1.0f);
    }
    
    // Value to Amplitude
    inline float valueToAmplitude(float value)
    {
        if (value < 0.001f) return 0.0f;
        float db = value * DB_RANGE - DB_RANGE;
        return std::pow(10.0f, db / 20.0f);
    }
    
    // HSV to RGB
    inline void hsvToRgb(float h, float s, float v, float& r, float& g, float& b)
    {
        if (s < 0.001f)
        {
            r = g = b = v;
            return;
        }
        
        h = std::fmod(h, 1.0f);
        if (h < 0) h += 1.0f;
        
        int i = static_cast<int>(h * 6.0f);
        float f = h * 6.0f - i;
        float p = v * (1.0f - s);
        float q = v * (1.0f - s * f);
        float t = v * (1.0f - s * (1.0f - f));
        
        switch (i % 6)
        {
            case 0: r = v; g = t; b = p; break;
            case 1: r = q; g = v; b = p; break;
            case 2: r = p; g = v; b = t; break;
            case 3: r = p; g = q; b = v; break;
            case 4: r = t; g = p; b = v; break;
            case 5: r = v; g = p; b = q; break;
            default: r = g = b = 0; break;
        }
    }
    
    // RGB to HSV
    inline void rgbToHsv(float r, float g, float b, float& h, float& s, float& v)
    {
        float maxC = std::max({r, g, b});
        float minC = std::min({r, g, b});
        float delta = maxC - minC;
        
        v = maxC;
        
        if (maxC < 0.001f)
        {
            s = 0;
            h = 0;
            return;
        }
        
        s = delta / maxC;
        
        if (delta < 0.001f)
        {
            h = 0;
            return;
        }
        
        if (r >= maxC)
            h = (g - b) / delta;
        else if (g >= maxC)
            h = 2.0f + (b - r) / delta;
        else
            h = 4.0f + (r - g) / delta;
        
        h /= 6.0f;
        if (h < 0) h += 1.0f;
    }
    
    // Hue to frequency bin index
    inline size_t hueToFrequencyBin(float hue, size_t fftSize, float sampleRate)
    {
        float freq = hueToFrequency(hue);
        float binFloat = freq * fftSize / sampleRate;
        size_t bin = static_cast<size_t>(std::round(binFloat));
        size_t numBins = fftSize / 2;
        return std::clamp(bin, size_t(0), numBins - 1);
    }
}
