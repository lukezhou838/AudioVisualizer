#pragma once

#include "Types.h"
#include <cmath>
#include <algorithm>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace avrt {

// Encoding parameters matching AudioVisualizer project
struct EncodingParams {
    int binsPerRow = 8;           // How many frequency bins per image row (power of 2: 1,2,4,8,16,32,64,128)
    float minFreq = 0.0f;         // Hz - also used for log Y mapping range
    float maxFreq = 20000.0f;     // Hz - also used for log Y mapping range
    float minDb = -120.0f;        // dB floor for amplitude (matches 24-bit WAV dynamic range)
    float maxDb = 0.0f;           // dB ceiling at 0dB (full scale, no headroom)
    bool useLogFrequency = true;  // Log mapping: hue → frequency (perceptual, equal octave resolution)
    bool useLogYMapping = false;  // If true, Y position uses logarithmic frequency mapping (perceptual)
                                  // If false, Y position uses linear bin index (lossless)
                                  // NOTE: This only affects ENCODE layout. Decode ALWAYS uses hue for frequency.
    int sampleRate = 48000;       // Needed for frequency calculations
    int fftSize = 2048;           // Needed for frequency calculations
    
    // Pixel-count weighting for decode (perceptual area-based amplitude scaling)
    // When enabled, bins with more pixels get amplitude boost relative to bins with fewer pixels
    // This creates a perceptual link: more visual area = louder sound
    bool usePixelCountWeighting = false;  // Enable pixel-count-weighted amplitude scaling
    float pixelCountExponent = 0.5f;      // 0.0=no weighting, 0.5=sqrt (recommended), 1.0=linear
    
    // Source-aware decode: skip the x2 magnitude multiplier for TD-generated visuals
    // The x2 exists because encode() averages L+R (divides by 2), but TD visuals never went through encode
    bool isExternalSource = false;  // true when decoding TD visuals (no x2 multiplier)
    
    // Temporal smoothing of amplitude envelope
    // NOTE: Smoothing is applied during encode, not decode. Set to 0 for lossless codec.
    float attackSmoothing = 0.0f;   // Attack time (0=instant, 1=very slow) - 0 for lossless
    float releaseSmoothing = 0.0f;  // Release time (0=instant, 1=very slow) - 0 for lossless
};

class HSVEncoder {
public:
    // Max hue used for encoding. HSV hue is circular (0 == 1 == red), so we cap
    // the encoded range to [0, MAX_ENCODE_HUE] to avoid wrap-around ambiguity.
    // hue=0 → minFreq, hue=MAX_ENCODE_HUE → maxFreq.
    static constexpr float MAX_ENCODE_HUE = 1.0f - 1.0f / 1024.0f;  // ~0.999
    // Encode spectral frame to visual frame using HSV mapping
    // ENCODING SPEC (all projects - 32-bit float pipeline):
    // - Y-axis: Rows of frequency bins (low at bottom, high at top), grouped by binsPerRow
    // - X-axis: Pan position (0=left, 1=right) with bins interleaved within each row
    // - Hue = Frequency (log scale 20Hz-20kHz mapped to 0-1)
    // - Saturation = Amplitude (dB scale -120dB to 0dB mapped to 0-1, 24-bit parity)
    // - Value = Phase (-π to +π mapped to 0-1)
    // outMaxSat and outDominantHue are optional: if non-null, receives max saturation and
    // dominant hue tracked during the encode loop, avoiding a separate post-encode pixel scan.
    static void encode(const SpectralFrame& spectral, VisualFrame& visual,
                       int imageWidth, int imageHeight,
                       const EncodingParams& params = EncodingParams(),
                       float* outMaxSat = nullptr, float* outDominantHue = nullptr);
    
    // Decode visual frame back to spectral frame (hue-based frequency detection)
    static void decode(const VisualFrame& visual, SpectralFrame& spectral,
                       int fftSize, int sampleRate,
                       const EncodingParams& params = EncodingParams());

    // Public utilities for testing and external use
    // HSV <-> RGB conversion
    static void hsvToRgb(float h, float s, float v, float& r, float& g, float& b);
    static void rgbToHsv(float r, float g, float b, float& h, float& s, float& v);
    
    // Frequency <-> Hue mapping (logarithmic)
    static float freqToHue(float freq, const EncodingParams& params);
    static float hueToFreq(float hue, const EncodingParams& params);
    
    // Amplitude <-> Saturation mapping
    static float ampToSaturation(float amplitude, const EncodingParams& params);
    static float saturationToAmp(float saturation, const EncodingParams& params);

    // Phase <-> Value mapping
    static float phaseToValue(float phase);
    static float valueToPhase(float value);

private:
    
    // Bin packing helpers (interleaved scheme from AudioVisualizer)
    // actualImageHeight parameter ensures Y coordinates are calculated for the actual texture size
    // When useLogY=true, Y is derived from frequency logarithmically (perceptual mapping)
    // When useLogY=false, Y is derived from bin index linearly (lossless mapping)
    static void binToPixel(size_t binIndex, float pan, float frequency, int imageWidth, int numBins,
                           int binsPerRow, int& outX, int& outY, int actualImageHeight,
                           const EncodingParams& params);
    static void pixelToBin(int x, int y, int imageWidth, int imageHeight, int binsPerRow,
                           size_t numBins, size_t& outBinIndex, float& outPan,
                           const EncodingParams& params);
};

} // namespace avrt
