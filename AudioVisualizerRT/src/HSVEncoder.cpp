#include "HSVEncoder.h"
#include <algorithm>
#include <cstring>
#include <cmath>
#include <iostream>

namespace avrt {

// ============================================================================
// HSV <-> RGB Conversion
// ============================================================================

void HSVEncoder::hsvToRgb(float h, float s, float v, float& r, float& g, float& b) {
    if (s <= 0.0f) {
        r = g = b = v;
        return;
    }
    
    float hh = h * 6.0f;
    if (hh >= 6.0f) hh = 0.0f;
    
    int i = static_cast<int>(hh);
    float ff = hh - i;
    float p = v * (1.0f - s);
    float q = v * (1.0f - (s * ff));
    float t = v * (1.0f - (s * (1.0f - ff)));
    
    switch (i) {
        case 0:  r = v; g = t; b = p; break;
        case 1:  r = q; g = v; b = p; break;
        case 2:  r = p; g = v; b = t; break;
        case 3:  r = p; g = q; b = v; break;
        case 4:  r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
}

void HSVEncoder::rgbToHsv(float r, float g, float b, float& h, float& s, float& v) {
    float maxVal = std::max({r, g, b});
    float minVal = std::min({r, g, b});
    float delta = maxVal - minVal;
    
    v = maxVal;
    
    if (maxVal <= 0.0f || delta <= 0.0f) {
        s = 0.0f;
        h = 0.0f;
        return;
    }
    
    s = delta / maxVal;
    
    if (r >= maxVal) {
        h = (g - b) / delta;
    } else if (g >= maxVal) {
        h = 2.0f + (b - r) / delta;
    } else {
        h = 4.0f + (r - g) / delta;
    }
    
    h /= 6.0f;
    if (h < 0.0f) h += 1.0f;
}

// ============================================================================
// Frequency <-> Hue (Logarithmic mapping matching AudioVisualizer)
// ============================================================================

float HSVEncoder::freqToHue(float freq, const EncodingParams& params) {
    freq = std::clamp(freq, params.minFreq, params.maxFreq);
    
    if (params.useLogFrequency) {
        float logMin = std::log10(params.minFreq);
        float logMax = std::log10(params.maxFreq);
        float logFreq = std::log10(freq);
        return std::clamp((logFreq - logMin) / (logMax - logMin), 0.0f, 1.0f);
    } else {
        return std::clamp((freq - params.minFreq) / (params.maxFreq - params.minFreq), 0.0f, 1.0f);
    }
}

float HSVEncoder::hueToFreq(float hue, const EncodingParams& params) {
    hue = std::clamp(hue, 0.0f, 1.0f);
    
    if (params.useLogFrequency) {
        float logMin = std::log10(params.minFreq);
        float logMax = std::log10(params.maxFreq);
        float logFreq = logMin + hue * (logMax - logMin);
        return std::pow(10.0f, logFreq);
    } else {
        return params.minFreq + hue * (params.maxFreq - params.minFreq);
    }
}

// ============================================================================
// Amplitude <-> Value (dB scale mapping)
// ============================================================================

float HSVEncoder::ampToValue(float amplitude, const EncodingParams& params) {
    if (amplitude < 1e-10f) return 0.0f;
    float db = 20.0f * std::log10(amplitude);
    return std::clamp((db - params.minDb) / (params.maxDb - params.minDb), 0.0f, 1.0f);
}

float HSVEncoder::valueToAmp(float value, const EncodingParams& params) {
    value = std::clamp(value, 0.0f, 1.0f);
    if (value < 0.001f) return 0.0f;
    float db = params.minDb + value * (params.maxDb - params.minDb);
    return std::pow(10.0f, db / 20.0f);
}

// ============================================================================
// Phase <-> Saturation
// ============================================================================

float HSVEncoder::phaseToSat(float phase) {
    // Map phase from [-π, π] to [0, 1]
    return std::clamp((phase + static_cast<float>(M_PI)) / (2.0f * static_cast<float>(M_PI)), 0.0f, 1.0f);
}

float HSVEncoder::satToPhase(float saturation) {
    // Map saturation from [0, 1] to [-π, π]
    return std::clamp(saturation, 0.0f, 1.0f) * 2.0f * static_cast<float>(M_PI) - static_cast<float>(M_PI);
}

// ============================================================================
// Bin Packing (matching AudioVisualizer interleaved scheme)
// ============================================================================

void HSVEncoder::binToPixel(size_t binIndex, float pan, int imageWidth, int numBins,
                            int binsPerRow, int& outX, int& outY, int actualImageHeight) {
    // Calculate required rows from bins and binsPerRow
    int requiredRows = (numBins + binsPerRow - 1) / binsPerRow;
    
    // Use actual image height if provided, otherwise calculate from bins
    int imageHeight = (actualImageHeight > 0) ? actualImageHeight : requiredRows;
    
    // Row = which group of bins (low frequencies at bottom, so flip Y)
    // When imageHeight > requiredRows, pixels occupy the bottom portion
    // When imageHeight <= requiredRows, pixels fill or exceed the image
    int row = static_cast<int>(binIndex / binsPerRow);
    outY = imageHeight - 1 - row;  // Low freq (high row) at bottom, high freq (low row) at top
    
    // Interleave bins within row: bin offset determines which "slot" in the interleave
    int binOffset = static_cast<int>(binIndex % binsPerRow);
    int sectionWidth = imageWidth / binsPerRow;
    
    // Pan position (0-1) mapped to section width
    int panX = static_cast<int>(pan * (sectionWidth - 1));
    panX = std::clamp(panX, 0, sectionWidth - 1);
    
    // Interleave: x = panX * binsPerRow + binOffset
    outX = panX * binsPerRow + binOffset;
    outX = std::clamp(outX, 0, imageWidth - 1);
}

void HSVEncoder::pixelToBin(int x, int y, int imageWidth, int imageHeight, int binsPerRow,
                            size_t numBins, size_t& outBinIndex, float& outPan) {
    // Calculate required rows (same as in binToPixel)
    int requiredRows = static_cast<int>((numBins + binsPerRow - 1) / binsPerRow);
    
    // Reverse Y flip - binToPixel uses: outY = imageHeight - 1 - row
    // So: row = imageHeight - 1 - y
    // But row is only valid if 0 <= row < requiredRows
    // When imageHeight > requiredRows, pixels are at the BOTTOM (y near imageHeight-1)
    int row = imageHeight - 1 - y;
    
    // Reverse interleave
    int binOffset = x % binsPerRow;
    int sectionWidth = imageWidth / binsPerRow;
    int panX = x / binsPerRow;
    
    // Calculate bin index
    outBinIndex = static_cast<size_t>(row * binsPerRow + binOffset);
    
    // Clamp to valid range (row might be negative or too large)
    if (row < 0 || row >= requiredRows || outBinIndex >= numBins) {
        outBinIndex = numBins; // Signal invalid bin (will be filtered out)
        outPan = 0.5f;
        return;
    }
    
    outPan = (sectionWidth > 1) ? static_cast<float>(panX) / (sectionWidth - 1) : 0.5f;
}

// ============================================================================
// Encode: Spectral -> Visual
// ============================================================================

// Debug counter for periodic output
static int s_encodeDebugCounter = 0;

void HSVEncoder::encode(const SpectralFrame& spectral, VisualFrame& visual, 
                        int imageWidth, int imageHeight,
                        const EncodingParams& params) {
    // Calculate required image height based on bins and binsPerRow
    int numBins = static_cast<int>(spectral.leftBins.size());
    int requiredHeight = (numBins + params.binsPerRow - 1) / params.binsPerRow;
    
    // Use provided height or required height, whichever is larger
    int actualHeight = std::max(imageHeight, requiredHeight);
    
    visual.resize(imageWidth, actualHeight);
    visual.timestamp = spectral.timestamp;
    
    // Clear the image
    std::fill(visual.pixels.begin(), visual.pixels.end(), 0.0f);
    
    // Debug: track Y range and bin range
    int minY = actualHeight, maxY = 0;
    int minBin = numBins, maxBin = 0;
    int pixelsWritten = 0;
    
    // Process each frequency bin
    for (int bin = 0; bin < numBins; ++bin) {
        const SpectralBin& leftBin = spectral.leftBins[bin];
        const SpectralBin& rightBin = spectral.rightBins[bin];
        
        // Combined magnitude and phase (stereo -> mono for encoding)
        float leftMag = leftBin.magnitude;
        float rightMag = rightBin.magnitude;
        float magnitude = (leftMag + rightMag) / 2.0f;
        float phase = (leftBin.phase + rightBin.phase) / 2.0f;
        
        // Calculate pan (0 = full left, 0.5 = center, 1 = full right)
        float pan = 0.5f;
        float totalMag = leftMag + rightMag;
        if (totalMag > 1e-10f) {
            pan = rightMag / totalMag;
        }
        
        // Skip very quiet bins
        float value = ampToValue(magnitude, params);
        if (value < 0.001f) continue;
        
        // Map to HSV
        float hue = freqToHue(leftBin.frequency, params);
        float saturation = phaseToSat(phase);
        
        // Convert to RGB
        float r, g, b;
        hsvToRgb(hue, saturation, value, r, g, b);
        
        // Calculate pixel position using bin packing - pass actualHeight for correct Y mapping
        int x, y;
        binToPixel(bin, pan, imageWidth, numBins, params.binsPerRow, x, y, actualHeight);
        
        // Write pixel
        if (y >= 0 && y < actualHeight && x >= 0 && x < imageWidth) {
            size_t idx = (static_cast<size_t>(y) * imageWidth + x) * 4;
            visual.pixels[idx + 0] = r;
            visual.pixels[idx + 1] = g;
            visual.pixels[idx + 2] = b;
            visual.pixels[idx + 3] = 1.0f;
            
            // Track Y range and bin range
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
            if (bin < minBin) minBin = bin;
            if (bin > maxBin) maxBin = bin;
            pixelsWritten++;
        }
    }
    
    // Periodic debug output
    s_encodeDebugCounter++;
    if (s_encodeDebugCounter % 500 == 1 && pixelsWritten > 0) {
        // Calculate expected Y for min/max bins
        int expectedMinY = actualHeight - 1 - (maxBin / params.binsPerRow);
        int expectedMaxY = actualHeight - 1 - (minBin / params.binsPerRow);
        std::cout << "Encode Debug: binsPerRow=" << params.binsPerRow 
                  << ", numBins=" << numBins
                  << ", Y range=[" << minY << "-" << maxY << "]"
                  << ", binRange=[" << minBin << "-" << maxBin << "]"
                  << ", expectedY=[" << expectedMinY << "-" << expectedMaxY << "]"
                  << ", pixels=" << pixelsWritten << "\n";
    }
}

// ============================================================================
// Decode: Visual -> Spectral (Hue-based frequency detection)
// ============================================================================

void HSVEncoder::decode(const VisualFrame& visual, SpectralFrame& spectral,
                        int fftSize, int sampleRate,
                        const EncodingParams& params) {
    int numBins = fftSize / 2 + 1;
    int imageWidth = visual.width;
    int imageHeight = visual.height;
    
    spectral.leftBins.resize(numBins);
    spectral.rightBins.resize(numBins);
    spectral.fftSize = fftSize;
    spectral.sampleRate = sampleRate;
    spectral.timestamp = visual.timestamp;
    
    float freqResolution = static_cast<float>(sampleRate) / fftSize;
    
    // Per-bin accumulators
    struct BinAccum {
        float maxValue = 0.0f;
        float saturationSum = 0.0f;
        float valueSum = 0.0f;
        float panWeightedSum = 0.0f;
        int pixelCount = 0;
    };
    std::vector<BinAccum> binData(numBins);
    
    // Scan all pixels - use HUE to determine frequency bin
    for (int y = 0; y < imageHeight; ++y) {
        for (int x = 0; x < imageWidth; ++x) {
            size_t pixelIdx = (static_cast<size_t>(y) * imageWidth + x) * 4;
            float r = visual.pixels[pixelIdx + 0];
            float g = visual.pixels[pixelIdx + 1];
            float b = visual.pixels[pixelIdx + 2];
            
            // Skip dark pixels
            float brightness = (r + g + b) / 3.0f;
            if (brightness < 0.001f) continue;
            
            // Convert to HSV
            float h, s, v;
            rgbToHsv(r, g, b, h, s, v);
            
            if (v < 0.001f) continue;
            
            // Use HUE to determine frequency bin
            float freq = hueToFreq(h, params);
            int bin = static_cast<int>(std::round(freq * fftSize / sampleRate));
            bin = std::clamp(bin, 0, numBins - 1);
            
            // Get pan from X position
            float pan = static_cast<float>(x) / static_cast<float>(imageWidth - 1);
            
            // Accumulate data for this bin
            BinAccum& acc = binData[bin];
            if (v > acc.maxValue) {
                acc.maxValue = v;
            }
            acc.saturationSum += s * v;
            acc.panWeightedSum += pan * v;
            acc.valueSum += v;
            acc.pixelCount++;
        }
    }
    
    // Build spectrum from accumulated bin data
    for (int bin = 0; bin < numBins; ++bin) {
        const BinAccum& acc = binData[bin];
        
        float frequency = bin * freqResolution;
        
        if (acc.maxValue < 0.001f) {
            // No data for this bin
            spectral.leftBins[bin] = {0.0f, 0.0f, frequency};
            spectral.rightBins[bin] = {0.0f, 0.0f, frequency};
            continue;
        }
        
        // Use MAX value to prevent clipping
        float magnitude = valueToAmp(acc.maxValue, params);
        
        // Weighted average saturation -> phase
        float avgSaturation = (acc.valueSum > 0.0f) ? (acc.saturationSum / acc.valueSum) : 0.5f;
        float phase = satToPhase(avgSaturation);
        
        // Weighted average pan
        float pan = (acc.valueSum > 0.0f) ? (acc.panWeightedSum / acc.valueSum) : 0.5f;
        pan = std::clamp(pan, 0.0f, 1.0f);
        
        // Calculate L/R magnitudes from pan
        float leftMag = magnitude * (1.0f - pan);
        float rightMag = magnitude * pan;
        
        spectral.leftBins[bin] = {leftMag, phase, frequency};
        spectral.rightBins[bin] = {rightMag, phase, frequency};
    }
}

} // namespace avrt
