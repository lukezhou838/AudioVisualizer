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
    float normalizedHue;
    if (params.useLogFrequency) {
        // Log mode: need epsilon to avoid log(0)
        float safeMinFreq = std::max(0.01f, params.minFreq);
        float safeMaxFreq = std::max(safeMinFreq + 1.0f, params.maxFreq);
        freq = std::clamp(freq, safeMinFreq, safeMaxFreq);
        float logMin = std::log10(safeMinFreq);
        float logMax = std::log10(safeMaxFreq);
        float logFreq = std::log10(freq);
        float range = logMax - logMin;
        if (range < 0.001f) return 0.5f * MAX_ENCODE_HUE;
        normalizedHue = (logFreq - logMin) / range;
    } else {
        // Linear mode: true 0Hz allowed
        float safeMinFreq = std::max(0.0f, params.minFreq);
        float safeMaxFreq = std::max(safeMinFreq + 1.0f, params.maxFreq);
        freq = std::clamp(freq, safeMinFreq, safeMaxFreq);
        float range = safeMaxFreq - safeMinFreq;
        if (range < 0.001f) return 0.5f * MAX_ENCODE_HUE;
        normalizedHue = (freq - safeMinFreq) / range;
    }
    // Scale to [0, MAX_ENCODE_HUE] to avoid HSV hue wrap (0 == 1 == red)
    return std::clamp(normalizedHue * MAX_ENCODE_HUE, 0.0f, MAX_ENCODE_HUE);
}

float HSVEncoder::hueToFreq(float hue, const EncodingParams& params) {
    // Scale from [0, MAX_ENCODE_HUE] back to [0, 1] normalized frequency position
    hue = std::clamp(hue, 0.0f, MAX_ENCODE_HUE);
    float normalizedHue = hue / MAX_ENCODE_HUE;
    
    if (params.useLogFrequency) {
        float safeMinFreq = std::max(0.01f, params.minFreq);
        float safeMaxFreq = std::max(safeMinFreq + 1.0f, params.maxFreq);
        float logMin = std::log10(safeMinFreq);
        float logMax = std::log10(safeMaxFreq);
        float logFreq = logMin + normalizedHue * (logMax - logMin);
        return std::pow(10.0f, logFreq);
    } else {
        // Linear mode: true 0Hz allowed
        float safeMinFreq = std::max(0.0f, params.minFreq);
        float safeMaxFreq = std::max(safeMinFreq + 1.0f, params.maxFreq);
        return safeMinFreq + normalizedHue * (safeMaxFreq - safeMinFreq);
    }
}

// ============================================================================
// Amplitude <-> Saturation (CORRECT SPEC: Saturation = Amplitude)
// ============================================================================

float HSVEncoder::ampToSaturation(float amplitude, const EncodingParams& params) {
    if (amplitude < 1e-10f) return 0.0f;
    float db = 20.0f * std::log10(amplitude);
    return std::clamp((db - params.minDb) / (params.maxDb - params.minDb), 0.0f, 1.0f);
}

float HSVEncoder::saturationToAmp(float saturation, const EncodingParams& params) {
    saturation = std::clamp(saturation, 0.0f, 1.0f);
    if (saturation < 0.001f) return 0.0f;
    float db = params.minDb + saturation * (params.maxDb - params.minDb);
    return std::pow(10.0f, db / 20.0f);
}

// ============================================================================
// Phase <-> Value (CORRECT SPEC: Value = Phase)
// ============================================================================

float HSVEncoder::phaseToValue(float phase) {
    // Map phase from [-π, π] to [1e-6, 1.0] to prevent the V=0 singularity which destroys Hue and Saturation
    float normalized = std::clamp((phase + static_cast<float>(M_PI)) / (2.0f * static_cast<float>(M_PI)), 0.0f, 1.0f);
    return 1e-6f + normalized * (1.0f - 1e-6f);
}

float HSVEncoder::valueToPhase(float value) {
    // Map value from [1e-6, 1.0] to [-π, π]
    float normalized = std::clamp((value - 1e-6f) / (1.0f - 1e-6f), 0.0f, 1.0f);
    return normalized * 2.0f * static_cast<float>(M_PI) - static_cast<float>(M_PI);
}

// ============================================================================
// Bin Packing (matching AudioVisualizer interleaved scheme)
// Supports both linear (lossless) and logarithmic (perceptual) Y mapping
// ============================================================================

void HSVEncoder::binToPixel(size_t binIndex, float pan, float frequency, int imageWidth, int numBins,
                            int binsPerRow, int& outX, int& outY, int actualImageHeight,
                            const EncodingParams& params) {
    int imageHeight = actualImageHeight;
    
    if (params.useLogYMapping) {
        // LOGARITHMIC Y MAPPING (perceptual)
        // Y is derived from frequency, not bin index
        // This gives perceptually uniform spacing (good for visualization)
        // Note: May cause bin collisions at high frequencies with small images
        
        // Guard against log(0)
        float safeMinFreq = std::max(0.01f, params.minFreq);
        float safeMaxFreq = std::max(safeMinFreq + 1.0f, params.maxFreq);
        
        // Clamp frequency to valid range
        float freq = std::clamp(frequency, safeMinFreq, safeMaxFreq);
        
        // Map frequency logarithmically to 0-1 range
        float logMin = std::log10(safeMinFreq);
        float logMax = std::log10(safeMaxFreq);
        float logFreq = std::log10(freq);
        float range = logMax - logMin;
        float normalizedY = (range > 0.001f) ? (logFreq - logMin) / range : 0.5f;
        
        // Convert to pixel Y (low frequencies at bottom = high Y values)
        int maxY = std::max(1, imageHeight - 1);
        outY = static_cast<int>((1.0f - normalizedY) * maxY);
        outY = std::clamp(outY, 0, imageHeight - 1);
        
        // X position: simple pan mapping (no bin interleaving in log mode)
        // Full width available for pan resolution
        int maxPanX = std::max(1, imageWidth - 1);
        int panX = static_cast<int>(std::round(pan * maxPanX));
        outX = std::clamp(panX, 0, imageWidth - 1);
    } else {
        // LINEAR Y MAPPING (lossless)
        // Y is derived from bin index (grouped by binsPerRow)
        // This guarantees each bin has a unique pixel location
        
        int requiredRows = (numBins + binsPerRow - 1) / binsPerRow;
        
        // Row = which group of bins (low frequencies at bottom, so flip Y)
        int row = static_cast<int>(binIndex / binsPerRow);
        outY = imageHeight - 1 - row;
        
        // Interleave bins within row: bin offset determines which "slot" in the interleave
        int binOffset = static_cast<int>(binIndex % binsPerRow);
        int sectionWidth = std::max(1, imageWidth / std::max(1, binsPerRow));
        
        // Pan position (0-1) mapped to section width
        // Force even maxPanX so pan=0.5 (center) maps to exact integer (lossless roundtrip)
        int maxPanX = std::max(0, sectionWidth - 1);
        if (maxPanX > 1 && (maxPanX & 1)) maxPanX--;  // Force even
        int panX = static_cast<int>(std::round(pan * maxPanX));
        panX = std::clamp(panX, 0, maxPanX);
        
        // Interleave: x = panX * binsPerRow + binOffset
        outX = panX * binsPerRow + binOffset;
        outX = std::clamp(outX, 0, imageWidth - 1);
    }
}

void HSVEncoder::pixelToBin(int x, int y, int imageWidth, int imageHeight, int binsPerRow,
                            size_t numBins, size_t& outBinIndex, float& outPan,
                            const EncodingParams& params) {
    
    if (params.useLogYMapping) {
        // LOGARITHMIC Y MAPPING (perceptual) - decode
        // Y was derived from frequency, so we need to reverse that
        
        // Guard against log(0)
        float safeMinFreq = std::max(0.01f, params.minFreq);
        float safeMaxFreq = std::max(safeMinFreq + 1.0f, params.maxFreq);
        
        // Convert Y back to normalized position (0=top=high freq, 1=bottom=low freq)
        int maxY = std::max(1, imageHeight - 1);
        float normalizedY = 1.0f - (static_cast<float>(y) / maxY);
        normalizedY = std::clamp(normalizedY, 0.0f, 1.0f);
        
        // Convert normalized position back to frequency (log scale)
        float logMin = std::log10(safeMinFreq);
        float logMax = std::log10(safeMaxFreq);
        float logFreq = logMin + normalizedY * (logMax - logMin);
        float frequency = std::pow(10.0f, logFreq);
        
        // Convert frequency to bin index
        float freqResolution = static_cast<float>(params.sampleRate) / params.fftSize;
        size_t binIndex = static_cast<size_t>(std::round(frequency / freqResolution));
        
        if (binIndex >= numBins) {
            outBinIndex = numBins; // Invalid
            outPan = 0.5f;
            return;
        }
        
        outBinIndex = binIndex;
        
        // X is simple pan position
        outPan = static_cast<float>(x) / (imageWidth - 1);
    } else {
        // LINEAR Y MAPPING (lossless) - decode
        int requiredRows = static_cast<int>((numBins + binsPerRow - 1) / binsPerRow);
        
        // Reverse Y flip
        int row = imageHeight - 1 - y;
        
        // Reverse interleave
        int binOffset = x % std::max(1, binsPerRow);
        int sectionWidth = std::max(1, imageWidth / std::max(1, binsPerRow));
        // Must match encode: force even maxPanX for exact roundtrip
        int maxPanX = std::max(0, sectionWidth - 1);
        if (maxPanX > 1 && (maxPanX & 1)) maxPanX--;  // Force even (must match encode)
        int panX = x / std::max(1, binsPerRow);
        panX = std::min(panX, maxPanX);  // Clamp to valid range
        
        // Calculate bin index
        outBinIndex = static_cast<size_t>(row * binsPerRow + binOffset);
        
        // Clamp to valid range
        if (row < 0 || row >= requiredRows || outBinIndex >= numBins) {
            outBinIndex = numBins; // Invalid
            outPan = 0.5f;
            return;
        }
        
        outPan = (maxPanX > 0) ? static_cast<float>(panX) / maxPanX : 0.5f;
    }
}

// ============================================================================
// Encode: Spectral -> Visual
// ============================================================================

// Debug counter for periodic output
static int s_encodeDebugCounter = 0;

void HSVEncoder::encode(const SpectralFrame& spectral, VisualFrame& visual,
                        int imageWidth, int imageHeight,
                        const EncodingParams& params,
                        float* outMaxSat, float* outDominantHue) {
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
    // Track max saturation and dominant hue across all written pixels (eliminates
    // separate post-encode full-image pixel scan in the processing thread).
    float encMaxSat = 0.0f;
    float encDomHue = 0.0f;
    float encDomSat = 0.0f;  // saturation of the dominant (most vivid) pixel
    
    // Process each frequency bin
    for (int bin = 0; bin < numBins; ++bin) {
        const SpectralBin& leftBin = spectral.leftBins[bin];
        const SpectralBin& rightBin = spectral.rightBins[bin];
        
        // Combined magnitude and phase (stereo -> mono for encoding)
        float leftMag = leftBin.magnitude;
        float rightMag = rightBin.magnitude;
        float magnitude = (leftMag + rightMag) / 2.0f;
        
        // Calculate pan (0 = full left, 0.5 = center, 1 = full right)
        float pan = 0.5f;
        float totalMag = leftMag + rightMag;
        if (totalMag > 1e-10f) {
            pan = rightMag / totalMag;
        }
        
        // Magnitude-weighted phase using vector addition correctly preserves phase coherence
          // across the -pi to pi wrap-around boundary, resolving 180-degree flip distortions on stereo audio.
          float phase;
          if (totalMag > 1e-10f) {
              float sin_sum = std::sin(leftBin.phase) * leftMag + std::sin(rightBin.phase) * rightMag;
              float cos_sum = std::cos(leftBin.phase) * leftMag + std::cos(rightBin.phase) * rightMag;
              phase = std::atan2(sin_sum, cos_sum);
          } else {
              phase = 0.0f;
          }
        
        // ENCODING SPEC: Hue=Frequency, Saturation=Amplitude, Value=Phase
        float saturation = ampToSaturation(magnitude, params);
        
        // Threshold lowered to 1e-7 to match decoder; writes alpha=0 marker
        // for truly silent bins so their position is preserved in the image.
        if (saturation < 1e-7f) {
            int x, y;
            binToPixel(bin, pan, leftBin.frequency, imageWidth, numBins, params.binsPerRow, x, y, actualHeight, params);
            if (y >= 0 && y < actualHeight && x >= 0 && x < imageWidth) {
                size_t idx = (static_cast<size_t>(y) * imageWidth + x) * 4;
                visual.pixels[idx + 3] = 0.0f;
            }
            continue;
        }
        
        // Map to HSV
        float hue = freqToHue(leftBin.frequency, params);
        float value = phaseToValue(phase);
        
        // Convert to RGB (32-bit float throughout)
        float r, g, b;
        hsvToRgb(hue, saturation, value, r, g, b);
        
        // Calculate pixel position using bin packing - pass actualHeight for correct Y mapping
        int x, y;
        binToPixel(bin, pan, leftBin.frequency, imageWidth, numBins, params.binsPerRow, x, y, actualHeight, params);
        
        // Write pixel
        if (y >= 0 && y < actualHeight && x >= 0 && x < imageWidth) {
            size_t idx = (static_cast<size_t>(y) * imageWidth + x) * 4;
            visual.pixels[idx + 0] = r;
            visual.pixels[idx + 1] = g;
            visual.pixels[idx + 2] = b;
            visual.pixels[idx + 3] = 1.0f;
            
            // Track max saturation and dominant hue inline (avoids post-encode pixel scan)
            if (saturation > encMaxSat) encMaxSat = saturation;
            if (saturation > encDomSat) { encDomSat = saturation; encDomHue = hue; }
            
            // Track Y range and bin range
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
            if (bin < minBin) minBin = bin;
            if (bin > maxBin) maxBin = bin;
            pixelsWritten++;
        }
    }
    
    // Assign optional output tracking results
    if (outMaxSat)      *outMaxSat     = encMaxSat;
    if (outDominantHue) *outDominantHue = encDomHue;

    // Periodic debug output
    s_encodeDebugCounter++;
    if (s_encodeDebugCounter % 500 == 1 && pixelsWritten > 0) {
        std::string yMode = params.useLogYMapping ? "Log" : "Linear";
        std::cout << "Encode Debug [" << yMode << " Y]: binsPerRow=" << params.binsPerRow 
                  << ", numBins=" << numBins
                  << ", Y range=[" << minY << "-" << maxY << "]"
                  << ", binRange=[" << minBin << "-" << maxBin << "]"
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

    // Pre-compute frequency scale constants once (avoids log10 per non-black pixel)
    // Must match freqToHue/hueToFreq: log mode uses 0.01f epsilon, linear mode allows true 0Hz
    float safeMinFreq_ = params.useLogFrequency ? std::max(0.01f, params.minFreq) : std::max(0.0f, params.minFreq);
    float safeMaxFreq_ = std::max(safeMinFreq_ + 1.0f, params.maxFreq);
    float logMin_      = 0.0f;
    float logRange_    = 1.0f;
    float linRange_    = safeMaxFreq_ - safeMinFreq_;
    if (params.useLogFrequency) {
        logMin_   = std::log10(safeMinFreq_);
        float lmax = std::log10(safeMaxFreq_);
        logRange_ = (lmax - logMin_ > 0.001f) ? lmax - logMin_ : 1.0f;
    }

    // Per-bin accumulators (CORRECT SPEC: S=Amplitude, V=Phase)
    struct BinAccum {
        float maxSaturation = 0.0f;  // Max amplitude (from saturation)
        float valueSum = 0.0f;       // Sum of phase values (from value, weighted)
        float satSum = 0.0f;         // For weighted averaging
        float panWeightedSum = 0.0f;
        int pixelCount = 0;
    };
    std::vector<BinAccum> binData(numBins);
    
    // Scan all pixels
    // RULE: Decode ALWAYS uses hue to determine frequency bin.
    // The Y-axis position is NEVER used for frequency determination.
    // This ensures consistent behaviour for both audio→visual→audio and visual→audio pipelines.
    for (int y = 0; y < imageHeight; ++y) {
        for (int x = 0; x < imageWidth; ++x) {
            size_t pixelIdx = (static_cast<size_t>(y) * imageWidth + x) * 4;
            float r = visual.pixels[pixelIdx + 0];
            float g = visual.pixels[pixelIdx + 1];
            float b = visual.pixels[pixelIdx + 2];
            
            // Skip dark pixels
            float brightness = (r + g + b) / 3.0f;
            if (brightness < 0.001f) continue;
            
            // Convert to HSV (32-bit float throughout)
            float h, s, v;
            rgbToHsv(r, g, b, h, s, v);
            
            // Skip pixels with no amplitude (saturation = amplitude)
            if (s < 0.001f) continue;
            
            // ALWAYS use hue to determine frequency bin
            // Scale from [0, MAX_ENCODE_HUE] back to [0, 1] normalized position
            float h_ = std::clamp(h, 0.0f, MAX_ENCODE_HUE) / MAX_ENCODE_HUE;
            float freq;
            if (params.useLogFrequency) {
                freq = std::pow(10.0f, logMin_ + h_ * logRange_);
            } else {
                freq = safeMinFreq_ + h_ * linRange_;
            }
            int bin = static_cast<int>(std::round(freq * fftSize / sampleRate));
            // Clamp to [1, numBins-2]: DC and Nyquist bins produce hop-rate artifacts
            bin = std::clamp(bin, 1, numBins - 2);
            
            // Pan from X position
            float pan = static_cast<float>(x) / static_cast<float>(std::max(1, imageWidth - 1));
            
            // Accumulate data for this bin (Saturation=Amplitude, Value=Phase)
            BinAccum& acc = binData[bin];
            if (s > acc.maxSaturation) {
                acc.maxSaturation = s;
            }
            acc.valueSum += v * s;  // Weight phase (value) by amplitude (saturation)
            acc.satSum += s;
            acc.panWeightedSum += pan * s;
            acc.pixelCount++;
        }
    }
    
    // Build spectrum from accumulated bin data
    // First pass: find max pixel count for normalization (if pixel-count weighting enabled)
    int maxPixelCount = 1;
    if (params.usePixelCountWeighting) {
        for (int bin = 0; bin < numBins; ++bin) {
            if (binData[bin].pixelCount > maxPixelCount) {
                maxPixelCount = binData[bin].pixelCount;
            }
        }
    }
    
    for (int bin = 0; bin < numBins; ++bin) {
        const BinAccum& acc = binData[bin];
        
        float frequency = bin * freqResolution;
        
        if (acc.maxSaturation < 0.001f) {
            // No data for this bin
            spectral.leftBins[bin] = {0.0f, 0.0f, frequency};
            spectral.rightBins[bin] = {0.0f, 0.0f, frequency};
            continue;
        }
        
        // Amplitude from saturation (use max to prevent clipping)
        float magnitude = saturationToAmp(acc.maxSaturation, params);
        
        // Apply pixel-count weighting if enabled
        // More pixels covering a frequency = perceptually louder
        if (params.usePixelCountWeighting && maxPixelCount > 1 && acc.pixelCount > 0) {
            float normalizedCount = static_cast<float>(acc.pixelCount) / static_cast<float>(maxPixelCount);
            float weight = std::pow(normalizedCount, params.pixelCountExponent);
            magnitude *= weight;
        }
        
        // Phase from value (weighted average)
        float avgValue = (acc.satSum > 0.0f) ? (acc.valueSum / acc.satSum) : 0.5f;
        float phase = valueToPhase(avgValue);
        
        // Weighted average pan
        float pan = (acc.satSum > 0.0f) ? (acc.panWeightedSum / acc.satSum) : 0.5f;
        pan = std::clamp(pan, 0.0f, 1.0f);
        
        // Calculate L/R magnitudes from pan
        // For internal round-trip (audio→visual→audio): encode() averages L+R (divides by 2),
        // so decode must multiply by 2 to reconstruct correct levels.
        // External sources also need x2: the additive synthesis produces single-sided
        // spectrum values that go through the same OLA normalisation path.
        float magMultiplier = 2.0f;
        float leftMag = magnitude * magMultiplier * (1.0f - pan);
        float rightMag = magnitude * magMultiplier * pan;
        
        spectral.leftBins[bin] = {leftMag, phase, frequency};
        spectral.rightBins[bin] = {rightMag, phase, frequency};
    }
}

} // namespace avrt
