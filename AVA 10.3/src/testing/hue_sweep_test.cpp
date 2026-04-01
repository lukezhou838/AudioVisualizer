// hue_sweep_test.cpp — Standalone test: sweep hue 0→1 through CPU decode
// and report the resulting frequency and bin for each hue step.
// Build: cl /EHsc /std:c++17 /I.. hue_sweep_test.cpp ../HSVEncoder.cpp /Fe:hue_sweep_test.exe
// Or include in CMake test target.

#include "../HSVEncoder.h"
#include "../Types.h"
#include <iostream>
#include <iomanip>
#include <cmath>
#include <vector>

using namespace avrt;

// Create a single-pixel visual frame at a given hue with full saturation and value
static VisualFrame makeHueFrame(float hue, int width, int height) {
    VisualFrame frame;
    frame.resize(width, height);

    // Convert hue (with S=1, V=1) to RGB
    float r, g, b;
    HSVEncoder::hsvToRgb(hue, 1.0f, 1.0f, r, g, b);

    // Fill every pixel with this colour
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            size_t idx = (static_cast<size_t>(y) * width + x) * 4;
            frame.pixels[idx + 0] = r;
            frame.pixels[idx + 1] = g;
            frame.pixels[idx + 2] = b;
            frame.pixels[idx + 3] = 1.0f;
        }
    }
    return frame;
}

static void runSweep(const char* label, const EncodingParams& params,
                     int fftSize, int sampleRate, int imageW, int imageH, int numSteps) {
    float freqResolution = static_cast<float>(sampleRate) / fftSize;
    int numBins = fftSize / 2 + 1;

    std::cout << "\n=== " << label << " ===\n";
    std::cout << "FFT=" << fftSize << "  SR=" << sampleRate
              << "  bins=" << numBins << "  freqRes=" << freqResolution << " Hz/bin\n";
    std::cout << "minFreq=" << params.minFreq << "  maxFreq=" << params.maxFreq
              << "  logFreq=" << (params.useLogFrequency ? "YES" : "NO") << "\n\n";

    std::cout << std::left
              << std::setw(8)  << "Hue"
              << std::setw(14) << "Freq(Hz)"
              << std::setw(10) << "Bin"
              << std::setw(14) << "BinFreq(Hz)"
              << std::setw(14) << "Magnitude"
              << "\n";
    std::cout << std::string(60, '-') << "\n";

    int prevBin = -1;
    int duplicateBins = 0;
    int deadBins = 0; // bins that never get hit

    std::vector<bool> binHit(numBins, false);

    for (int step = 0; step <= numSteps; ++step) {
        float hue = static_cast<float>(step) / numSteps;
        VisualFrame frame = makeHueFrame(hue, imageW, imageH);

        SpectralFrame spectral;
        HSVEncoder::decode(frame, spectral, fftSize, sampleRate, params);

        // Find the dominant bin (highest magnitude)
        int domBin = 0;
        float domMag = 0.0f;
        for (int b = 0; b < numBins; ++b) {
            float m = spectral.leftBins[b].magnitude;
            if (m > domMag) {
                domMag = m;
                domBin = b;
            }
        }

        float domFreq = domBin * freqResolution;
        binHit[domBin] = true;

        if (domBin == prevBin) duplicateBins++;
        prevBin = domBin;

        // Print every 10th step, plus first/last and notable transitions
        if (step % (numSteps / 50) == 0 || step == numSteps || step <= 5 || step >= numSteps - 5) {
            // Also compute hueToFreq for comparison
            float mappedFreq = HSVEncoder::hueToFreq(hue, params);
            std::cout << std::fixed << std::setprecision(4)
                      << std::setw(8) << hue
                      << std::setw(14) << std::setprecision(2) << mappedFreq
                      << std::setw(10) << domBin
                      << std::setw(14) << domFreq
                      << std::setw(14) << std::setprecision(6) << domMag
                      << "\n";
        }
    }

    // Count dead bins
    for (int b = 0; b < numBins; ++b) {
        if (!binHit[b]) deadBins++;
    }

    int uniqueBinsHit = numBins - deadBins;
    std::cout << "\n--- Summary ---\n";
    std::cout << "Steps: " << numSteps + 1 << "\n";
    std::cout << "Unique bins hit: " << uniqueBinsHit << " / " << numBins << "\n";
    std::cout << "Dead bins (never hit): " << deadBins << "\n";
    std::cout << "Duplicate-bin steps: " << duplicateBins << " / " << numSteps << "\n";

    // Show first and last bins hit
    for (int b = 0; b < numBins && b < 10; ++b) {
        std::cout << "  bin " << b << " (" << b * freqResolution << " Hz): "
                  << (binHit[b] ? "HIT" : "MISS") << "\n";
    }
    std::cout << "  ...\n";
    for (int b = std::max(0, numBins - 5); b < numBins; ++b) {
        std::cout << "  bin " << b << " (" << b * freqResolution << " Hz): "
                  << (binHit[b] ? "HIT" : "MISS") << "\n";
    }
}

int main() {
    std::cout << "=== HUE SWEEP DECODE TEST ===\n";
    std::cout << "Tests what frequency/bin results from each hue value through HSVEncoder::decode()\n";
    std::cout << "Bins clamped to [1, numBins-2] — DC (bin 0) is excluded to prevent hop-rate artifacts.\n\n";

    int fftSize = 4096;
    int sampleRate = 48000;
    int imageW = 64;
    int imageH = 64;
    int numSteps = 1000;

    float hopRate = static_cast<float>(sampleRate) / 1024.0f;  // 46.875 Hz

    // ---- Test 1: Log mode ----
    {
        EncodingParams params;
        params.minFreq = 0.0f;
        params.maxFreq = 20000.0f;
        params.useLogFrequency = true;
        params.binsPerRow = 8;
        params.sampleRate = sampleRate;
        params.fftSize = fftSize;
        runSweep("LOG MODE (minFreq=0, maxFreq=20000)",
                 params, fftSize, sampleRate, imageW, imageH, numSteps);
    }

    // ---- Test 2: Linear mode ----
    {
        EncodingParams params;
        params.minFreq = 0.0f;
        params.maxFreq = 20000.0f;
        params.useLogFrequency = false;
        params.binsPerRow = 8;
        params.sampleRate = sampleRate;
        params.fftSize = fftSize;
        runSweep("LINEAR MODE (minFreq=0, maxFreq=20000)",
                 params, fftSize, sampleRate, imageW, imageH, numSteps);
    }

    // ---- Test 3: Encode → decode roundtrip check ----
    {
        std::cout << "\n=== ENCODE <-> DECODE ROUNDTRIP ===\n";
        float freqRes = static_cast<float>(sampleRate) / fftSize;
        int numBins = fftSize / 2 + 1;

        for (bool logMode : {true, false}) {
            EncodingParams params;
            params.minFreq = 0.0f;
            params.maxFreq = 20000.0f;
            params.useLogFrequency = logMode;
            std::cout << "\nMode: " << (logMode ? "LOG" : "LINEAR") << "\n";
            std::cout << "Freq(In)     Hue(Enc)     Freq(Dec)    Bin     BinFreq    Match?\n";
            std::cout << std::string(70, '-') << "\n";

            float testFreqs[] = {0.0f, 10.0f, 20.0f, 46.875f, 100.0f, 440.0f, 1000.0f, 5000.0f, 10000.0f, 20000.0f};
            for (float freq : testFreqs) {
                float hue = HSVEncoder::freqToHue(freq, params);
                float decoded = HSVEncoder::hueToFreq(hue, params);
                int bin = static_cast<int>(std::round(decoded * fftSize / sampleRate));
                bin = std::clamp(bin, 1, numBins - 2);
                float binFreq = bin * freqRes;
                bool match = std::abs(binFreq - freq) < freqRes;
                std::cout << std::fixed << std::setprecision(2)
                          << std::setw(12) << freq
                          << std::setw(12) << std::setprecision(4) << hue
                          << std::setw(12) << std::setprecision(2) << decoded
                          << std::setw(8)  << bin
                          << std::setw(12) << binFreq
                          << "    " << (match ? "OK" : "MISMATCH") << "\n";
            }
        }
    }

    // ---- Test 4: Diagnostic display formula check ----
    {
        std::cout << "\n=== DIAGNOSTIC DISPLAY CHECK ===\n";
        std::cout << "Verifies that hueToFreq matches the actual GPU decode formula.\n";
        EncodingParams logParams;
        logParams.minFreq = 0.0f;
        logParams.maxFreq = 20000.0f;
        logParams.useLogFrequency = true;

        float testHues[] = {0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 0.999f};
        std::cout << "Hue      hueToFreq    OLD_formula(20*1000^h)   Match?\n";
        std::cout << std::string(60, '-') << "\n";
        for (float h : testHues) {
            float correct = HSVEncoder::hueToFreq(h, logParams);
            float oldFormula = 20.0f * std::pow(20000.0f / 20.0f, h);
            bool match = std::abs(correct - oldFormula) < 1.0f;
            std::cout << std::fixed
                      << std::setw(8) << std::setprecision(3) << h
                      << std::setw(14) << std::setprecision(2) << correct
                      << std::setw(24) << oldFormula
                      << "    " << (match ? "SAME" : "DIFFERENT") << "\n";
        }
    }

    // ---- Audibility warning ----
    {
        std::cout << "\n=== AUDIBILITY ANALYSIS ===\n";
        float freqRes = static_cast<float>(sampleRate) / fftSize;
        std::cout << "Hop rate (46.875 Hz artifact source): " << hopRate << " Hz\n";
        std::cout << "Bin 0 = DC (" << 0 * freqRes << " Hz) — INAUDIBLE, causes hop-rate artifact\n";
        std::cout << "Bin 1 = " << 1 * freqRes << " Hz — lowest audible bin\n";
        std::cout << "Human hearing lower limit: ~20 Hz (bin 2 at " << 2 * freqRes << " Hz)\n\n";

        for (bool logMode : {true, false}) {
            EncodingParams params;
            params.minFreq = 0.0f;
            params.maxFreq = 20000.0f;
            params.useLogFrequency = logMode;

            // Find first hue that maps to bin >= 2 (audible above 20 Hz)
            float firstAudibleHue = -1.0f;
            for (int step = 0; step <= 10000; ++step) {
                float hue = static_cast<float>(step) / 10000.0f;
                float freq = HSVEncoder::hueToFreq(hue, params);
                int bin = static_cast<int>(std::round(freq * fftSize / sampleRate));
                bin = std::clamp(bin, 1, fftSize / 2);
                if (bin >= 2) {
                    firstAudibleHue = hue;
                    break;
                }
            }
            std::cout << (logMode ? "LOG" : "LINEAR")
                      << " mode: first audible hue (bin>=2, >20Hz) = " << std::fixed << std::setprecision(4) << firstAudibleHue
                      << " (" << (firstAudibleHue * 100.0f) << "% of hue range is sub-audible)\n";
        }
    }

    return 0;
}
