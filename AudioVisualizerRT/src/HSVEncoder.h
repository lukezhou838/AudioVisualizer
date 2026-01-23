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
    float minFreq = 20.0f;        // Hz
    float maxFreq = 20000.0f;     // Hz
    float minDb = -80.0f;         // dB floor for amplitude
    float maxDb = 0.0f;           // dB ceiling for amplitude
    bool useLogFrequency = true;  // Log scale for frequency mapping
};

class HSVEncoder {
public:
    // Encode spectral frame to visual frame using HSV mapping
    // Matching AudioVisualizer encoding:
    // - Y-axis: Rows of frequency bins (low at bottom, high at top), grouped by binsPerRow
    // - X-axis: Pan position (0=left, 1=right) with bins interleaved within each row
    // - Hue = Frequency (log scale 20Hz-20kHz mapped to 0-1)
    // - Saturation = Phase (-π to +π mapped to 0-1)
    // - Value = Amplitude (dB scale -80dB to 0dB mapped to 0-1)
    static void encode(const SpectralFrame& spectral, VisualFrame& visual, 
                       int imageWidth, int imageHeight,
                       const EncodingParams& params = EncodingParams());
    
    // Decode visual frame back to spectral frame (hue-based frequency detection)
    static void decode(const VisualFrame& visual, SpectralFrame& spectral,
                       int fftSize, int sampleRate,
                       const EncodingParams& params = EncodingParams());

private:
    // HSV <-> RGB conversion
    static void hsvToRgb(float h, float s, float v, float& r, float& g, float& b);
    static void rgbToHsv(float r, float g, float b, float& h, float& s, float& v);
    
    // Frequency <-> Hue mapping (logarithmic)
    static float freqToHue(float freq, const EncodingParams& params);
    static float hueToFreq(float hue, const EncodingParams& params);
    
    // Amplitude <-> Value mapping (dB scale)
    static float ampToValue(float amplitude, const EncodingParams& params);
    static float valueToAmp(float value, const EncodingParams& params);
    
    // Phase <-> Saturation mapping
    static float phaseToSat(float phase);
    static float satToPhase(float saturation);
    
    // Bin packing helpers (interleaved scheme from AudioVisualizer)
    // actualImageHeight parameter ensures Y coordinates are calculated for the actual texture size
    static void binToPixel(size_t binIndex, float pan, int imageWidth, int numBins,
                           int binsPerRow, int& outX, int& outY, int actualImageHeight = 0);
    static void pixelToBin(int x, int y, int imageWidth, int imageHeight, int binsPerRow,
                           size_t numBins, size_t& outBinIndex, float& outPan);
};

} // namespace avrt
