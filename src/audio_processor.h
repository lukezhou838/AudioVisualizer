#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define _USE_MATH_DEFINES

#include <vector>
#include <string>
#include <complex>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <algorithm>
#include <iomanip>
#include <filesystem>
#include "exr_io.h"

namespace fs = std::filesystem;

// ============================================================================
// WAV Reader/Writer (header-only)
// ============================================================================

struct AudioData {
    std::vector<double> leftChannel;
    std::vector<double> rightChannel;
    uint32_t sampleRate = 44100;
    uint16_t bitsPerSample = 16;
    uint16_t numChannels = 2;
    double duration = 0.0;
    size_t totalSamples = 0;
};

class WavReader {
public:
    static AudioData readFile(const std::string& filename) {
        std::ifstream file(filename, std::ios::binary);
        if (!file) {
            throw std::runtime_error("Cannot open file: " + filename);
        }
        
        char riff[4];
        file.read(riff, 4);
        if (std::string(riff, 4) != "RIFF") {
            throw std::runtime_error("Not a valid WAV file");
        }
        
        uint32_t chunkSize;
        file.read(reinterpret_cast<char*>(&chunkSize), 4);
        
        char wave[4];
        file.read(wave, 4);
        if (std::string(wave, 4) != "WAVE") {
            throw std::runtime_error("Not a valid WAV file");
        }
        
        AudioData audio;
        bool foundFmt = false, foundData = false;
        uint16_t audioFormat = 0;
        uint16_t numChannels = 0;
        uint32_t sampleRate = 0;
        uint16_t bitsPerSample = 0;
        
        while (file && (!foundFmt || !foundData)) {
            char subchunkId[4];
            uint32_t subchunkSize;
            
            file.read(subchunkId, 4);
            file.read(reinterpret_cast<char*>(&subchunkSize), 4);
            
            std::string chunkId(subchunkId, 4);
            
            if (chunkId == "fmt ") {
                file.read(reinterpret_cast<char*>(&audioFormat), 2);
                file.read(reinterpret_cast<char*>(&numChannels), 2);
                file.read(reinterpret_cast<char*>(&sampleRate), 4);
                uint32_t byteRate;
                file.read(reinterpret_cast<char*>(&byteRate), 4);
                uint16_t blockAlign;
                file.read(reinterpret_cast<char*>(&blockAlign), 2);
                file.read(reinterpret_cast<char*>(&bitsPerSample), 2);
                
                if (subchunkSize > 16) {
                    file.seekg(subchunkSize - 16, std::ios::cur);
                }
                
                audio.sampleRate = sampleRate;
                audio.bitsPerSample = bitsPerSample;
                audio.numChannels = numChannels;
                foundFmt = true;
            }
            else if (chunkId == "data") {
                size_t bytesPerSample = bitsPerSample / 8;
                size_t totalSamples = subchunkSize / bytesPerSample;
                size_t samplesPerChannel = totalSamples / numChannels;
                
                audio.leftChannel.resize(samplesPerChannel);
                if (numChannels >= 2) {
                    audio.rightChannel.resize(samplesPerChannel);
                }
                
                std::vector<char> buffer(subchunkSize);
                file.read(buffer.data(), subchunkSize);
                
                for (size_t i = 0; i < samplesPerChannel; ++i) {
                    size_t offset = i * numChannels * bytesPerSample;
                    
                    double leftSample = readSample(buffer.data() + offset, bitsPerSample, audioFormat);
                    audio.leftChannel[i] = leftSample;
                    
                    if (numChannels >= 2) {
                        double rightSample = readSample(buffer.data() + offset + bytesPerSample, bitsPerSample, audioFormat);
                        audio.rightChannel[i] = rightSample;
                    } else {
                        audio.rightChannel = audio.leftChannel;
                    }
                }
                
                audio.totalSamples = samplesPerChannel;
                audio.duration = static_cast<double>(samplesPerChannel) / sampleRate;
                foundData = true;
            }
            else {
                file.seekg(subchunkSize, std::ios::cur);
            }
        }
        
        if (!foundFmt || !foundData) {
            throw std::runtime_error("Invalid WAV file structure");
        }
        
        return audio;
    }
    
    static bool writeFile(const std::string& filename, const AudioData& audio) {
        std::ofstream file(filename, std::ios::binary);
        if (!file) return false;
        
        uint32_t sampleRate = audio.sampleRate;
        uint16_t numChannels = 2;
        uint16_t bitsPerSample = 16;
        uint32_t bytesPerSample = bitsPerSample / 8;
        uint32_t byteRate = sampleRate * numChannels * bytesPerSample;
        uint16_t blockAlign = numChannels * bytesPerSample;
        
        size_t numSamples = audio.leftChannel.size();
        uint32_t dataSize = static_cast<uint32_t>(numSamples * numChannels * bytesPerSample);
        uint32_t fileSize = 36 + dataSize;
        
        file.write("RIFF", 4);
        file.write(reinterpret_cast<const char*>(&fileSize), 4);
        file.write("WAVE", 4);
        
        file.write("fmt ", 4);
        uint32_t fmtSize = 16;
        file.write(reinterpret_cast<const char*>(&fmtSize), 4);
        uint16_t audioFormat = 1;
        file.write(reinterpret_cast<const char*>(&audioFormat), 2);
        file.write(reinterpret_cast<const char*>(&numChannels), 2);
        file.write(reinterpret_cast<const char*>(&sampleRate), 4);
        file.write(reinterpret_cast<const char*>(&byteRate), 4);
        file.write(reinterpret_cast<const char*>(&blockAlign), 2);
        file.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
        
        file.write("data", 4);
        file.write(reinterpret_cast<const char*>(&dataSize), 4);
        
        for (size_t i = 0; i < numSamples; ++i) {
            double leftSample = std::clamp(audio.leftChannel[i], -1.0, 1.0);
            double rightSample = (i < audio.rightChannel.size()) 
                ? std::clamp(audio.rightChannel[i], -1.0, 1.0) 
                : leftSample;
            
            int16_t left16 = static_cast<int16_t>(leftSample * 32767.0);
            int16_t right16 = static_cast<int16_t>(rightSample * 32767.0);
            
            file.write(reinterpret_cast<const char*>(&left16), 2);
            file.write(reinterpret_cast<const char*>(&right16), 2);
        }
        
        return true;
    }
    
private:
    static double readSample(const char* data, uint16_t bitsPerSample, uint16_t format) {
        if (format == 3) {
            if (bitsPerSample == 32) {
                float sample;
                std::memcpy(&sample, data, 4);
                return static_cast<double>(sample);
            } else if (bitsPerSample == 64) {
                double sample;
                std::memcpy(&sample, data, 8);
                return sample;
            }
        }
        
        switch (bitsPerSample) {
            case 8: {
                uint8_t sample = *reinterpret_cast<const uint8_t*>(data);
                return (static_cast<double>(sample) - 128.0) / 128.0;
            }
            case 16: {
                int16_t sample;
                std::memcpy(&sample, data, 2);
                return static_cast<double>(sample) / 32768.0;
            }
            case 24: {
                int32_t sample = 0;
                std::memcpy(&sample, data, 3);
                if (sample & 0x800000) sample |= 0xFF000000;
                return static_cast<double>(sample) / 8388608.0;
            }
            case 32: {
                int32_t sample;
                std::memcpy(&sample, data, 4);
                return static_cast<double>(sample) / 2147483648.0;
            }
            default:
                return 0.0;
        }
    }
};

// ============================================================================
// FFT Implementation (Cooley-Tukey radix-2)
// ============================================================================

class FFT {
public:
    static std::vector<std::complex<double>> fft(const std::vector<double>& input) {
        size_t n = input.size();
        std::vector<std::complex<double>> data(n);
        for (size_t i = 0; i < n; ++i) {
            data[i] = std::complex<double>(input[i], 0.0);
        }
        fftInPlace(data, false);
        return data;
    }
    
    static std::vector<double> ifft(const std::vector<std::complex<double>>& input) {
        std::vector<std::complex<double>> data = input;
        fftInPlace(data, true);
        
        std::vector<double> result(data.size());
        double scale = 1.0 / data.size();
        for (size_t i = 0; i < data.size(); ++i) {
            result[i] = data[i].real() * scale;
        }
        return result;
    }
    
    static std::vector<double> frequencyBins(size_t fftSize, uint32_t sampleRate) {
        std::vector<double> frequencies(fftSize / 2);
        double binWidth = static_cast<double>(sampleRate) / fftSize;
        for (size_t i = 0; i < fftSize / 2; ++i) {
            frequencies[i] = i * binWidth;
        }
        return frequencies;
    }
    
private:
    static void fftInPlace(std::vector<std::complex<double>>& data, bool inverse) {
        size_t n = data.size();
        if (n <= 1) return;
        
        for (size_t i = 1, j = 0; i < n; ++i) {
            size_t bit = n >> 1;
            while (j & bit) {
                j ^= bit;
                bit >>= 1;
            }
            j ^= bit;
            if (i < j) std::swap(data[i], data[j]);
        }
        
        for (size_t len = 2; len <= n; len <<= 1) {
            double angle = (inverse ? 2.0 : -2.0) * M_PI / len;
            std::complex<double> wlen(std::cos(angle), std::sin(angle));
            
            for (size_t i = 0; i < n; i += len) {
                std::complex<double> w(1.0, 0.0);
                for (size_t j = 0; j < len / 2; ++j) {
                    std::complex<double> u = data[i + j];
                    std::complex<double> v = data[i + j + len/2] * w;
                    data[i + j] = u + v;
                    data[i + j + len/2] = u - v;
                    w *= wlen;
                }
            }
        }
    }
};

// ============================================================================
// Color Space Conversion
// ============================================================================

struct HSV {
    float h;  // 0-1 (hue)
    float s;  // 0-1 (saturation)
    float v;  // 0-1 (value)
};

struct RGB {
    float r, g, b;
};

inline RGB hsvToRgb(const HSV& hsv) {
    RGB rgb;
    
    if (hsv.s <= 0.0f) {
        rgb.r = rgb.g = rgb.b = hsv.v;
        return rgb;
    }
    
    float h = hsv.h * 6.0f;
    if (h >= 6.0f) h = 0.0f;
    
    int i = static_cast<int>(h);
    float f = h - i;
    float p = hsv.v * (1.0f - hsv.s);
    float q = hsv.v * (1.0f - hsv.s * f);
    float t = hsv.v * (1.0f - hsv.s * (1.0f - f));
    
    switch (i) {
        case 0:  rgb.r = hsv.v; rgb.g = t;     rgb.b = p;     break;
        case 1:  rgb.r = q;     rgb.g = hsv.v; rgb.b = p;     break;
        case 2:  rgb.r = p;     rgb.g = hsv.v; rgb.b = t;     break;
        case 3:  rgb.r = p;     rgb.g = q;     rgb.b = hsv.v; break;
        case 4:  rgb.r = t;     rgb.g = p;     rgb.b = hsv.v; break;
        default: rgb.r = hsv.v; rgb.g = p;     rgb.b = q;     break;
    }
    
    return rgb;
}

inline HSV rgbToHsv(const RGB& rgb) {
    HSV hsv;
    
    float maxVal = std::max({rgb.r, rgb.g, rgb.b});
    float minVal = std::min({rgb.r, rgb.g, rgb.b});
    float delta = maxVal - minVal;
    
    hsv.v = maxVal;
    
    if (maxVal <= 0.0f || delta <= 0.0f) {
        hsv.s = 0.0f;
        hsv.h = 0.0f;
        return hsv;
    }
    
    hsv.s = delta / maxVal;
    
    if (rgb.r >= maxVal) {
        hsv.h = (rgb.g - rgb.b) / delta;
    } else if (rgb.g >= maxVal) {
        hsv.h = 2.0f + (rgb.b - rgb.r) / delta;
    } else {
        hsv.h = 4.0f + (rgb.r - rgb.g) / delta;
    }
    
    hsv.h /= 6.0f;
    if (hsv.h < 0.0f) hsv.h += 1.0f;
    
    return hsv;
}

// ============================================================================
// Frame Data (for efficient sparse processing)
// ============================================================================

struct BinData {
    size_t binIndex;     // Y position (frequency bin)
    float pan;           // X position (0-1, maps to image width)
    float hue;           // H (frequency mapped to 0-1)
    float saturation;    // S (phase mapped to 0-1)
    float value;         // V (amplitude mapped to 0-1)
    
    bool hasData() const { return value > 0.001f; }
};

struct FrameData {
    std::vector<BinData> bins;
    size_t frameIndex;
    
    // For realtime: track which bins changed since last frame
    std::vector<bool> changedBins;
};

// Phase handling modes for visual→audio conversion
enum class PhaseMode {
    DATA,   // Read phase directly from saturation (lossless round-trip)
    SMART,  // Hybrid: accumulate when static, blend to new value when changed
    GEN     // Pure accumulation, saturation = modulation depth
};

// ============================================================================
// Audio Visual Processor
// ============================================================================

class AudioVisualProcessor {
public:
    // Fixed parameters (no metadata - reconstruction relies on these conventions)
    static constexpr size_t DEFAULT_FFT_SIZE = 4096;
    static constexpr size_t DEFAULT_HOP_SIZE = 1024;
    static constexpr uint32_t DEFAULT_SAMPLE_RATE = 44100;
    
    // Default: 1280x1024 (BPR=2, width=1280)
    static constexpr int DEFAULT_IMAGE_WIDTH = 1280;
    static constexpr int DEFAULT_BINS_PER_ROW = 2;
    
    // Constructor with explicit width and binsPerRow
    AudioVisualProcessor(size_t fftSize = DEFAULT_FFT_SIZE, size_t hopSize = DEFAULT_HOP_SIZE, 
                         int imageWidth = DEFAULT_IMAGE_WIDTH, int binsPerRow = DEFAULT_BINS_PER_ROW)
        : m_fftSize(fftSize), m_hopSize(hopSize), m_numBins(fftSize / 2), 
          m_imageWidth(imageWidth), m_binsPerRow(binsPerRow) {
        // Validate bins per row (must be power of 2, 1-128)
        if (m_binsPerRow < 1) m_binsPerRow = 1;
        if (m_binsPerRow > 128) m_binsPerRow = 128;
        // Round to nearest power of 2
        int valid[] = {1, 2, 4, 8, 16, 32, 64, 128};
        int closest = 1;
        for (int v : valid) {
            if (v <= m_binsPerRow) closest = v;
        }
        m_binsPerRow = closest;
        m_sectionWidth = m_imageWidth / m_binsPerRow;
        
        // Ensure section width is at least 1
        if (m_sectionWidth < 1) m_sectionWidth = 1;
    }
    
    // Factory for square images
    static AudioVisualProcessor createSquare(int size, size_t fftSize = DEFAULT_FFT_SIZE, 
                                              size_t hopSize = DEFAULT_HOP_SIZE) {
        // Calculate binsPerRow from size (2048 bins total for fftSize=4096)
        size_t numBins = fftSize / 2;
        int binsPerRow = static_cast<int>((numBins + size - 1) / size);
        // Round up to power of 2
        int valid[] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048};
        for (int v : valid) {
            if (v >= binsPerRow) {
                binsPerRow = v;
                break;
            }
        }
        return AudioVisualProcessor(fftSize, hopSize, size, binsPerRow);
    }
    
    // ========================================================================
    // Pixel Position Helpers (interleaved bin packing scheme)
    // ========================================================================
    
    // Convert bin index and pan to pixel position
    // Y-axis: 0 = highest frequency, height-1 = lowest frequency (flipped for visual)
    // X-axis: Bins are interleaved - adjacent bins use adjacent pan positions
    //         e.g., with BPR=2: x=0,2,4... is bin0, x=1,3,5... is bin1
    void binToPixel(size_t binIndex, float pan, int& outX, int& outY) const {
        int imageHeight = getImageHeight();
        int row = static_cast<int>(binIndex / m_binsPerRow);
        // Flip Y so low frequencies are at bottom (row 0 -> y = height-1)
        outY = imageHeight - 1 - row;
        
        // Interleave bins: pan position determines base X, bin offset interleaves
        int binOffset = static_cast<int>(binIndex % m_binsPerRow);
        int panPositions = m_sectionWidth;  // Total pan positions per bin
        int panX = static_cast<int>(pan * (panPositions - 1));
        panX = std::clamp(panX, 0, panPositions - 1);
        // Interleave: x = panX * binsPerRow + binOffset
        outX = panX * m_binsPerRow + binOffset;
    }
    
    // Convert pixel position back to bin index and pan
    void pixelToBin(int x, int y, size_t& outBinIndex, float& outPan) const {
        int imageHeight = getImageHeight();
        // Reverse Y flip
        int row = imageHeight - 1 - y;
        
        // Reverse interleave: binOffset = x % binsPerRow, panX = x / binsPerRow
        int binOffset = x % m_binsPerRow;
        int panX = x / m_binsPerRow;
        
        outBinIndex = static_cast<size_t>(row * m_binsPerRow + binOffset);
        int panPositions = m_sectionWidth;
        outPan = (panPositions > 1) ? static_cast<float>(panX) / (panPositions - 1) : 0.5f;
    }
    
    // Get current settings
    int getBinsPerRow() const { return m_binsPerRow; }
    int getSectionWidth() const { return m_sectionWidth; }
    int getImageWidth() const { return m_imageWidth; }
    int getImageHeight() const { 
        return static_cast<int>((m_numBins + m_binsPerRow - 1) / m_binsPerRow); 
    }
    
    // ========================================================================
    // Audio to Image Sequence (NO METADATA - relies on fixed conventions)
    // ========================================================================
    
    size_t audioToImageSequence(const AudioData& audio, const std::string& outputDir) {
        fs::create_directories(outputDir);
        
        std::vector<double> window = createHannWindow(m_fftSize);
        std::vector<double> frequencies = FFT::frequencyBins(m_fftSize, audio.sampleRate);
        
        size_t numSamples = audio.leftChannel.size();
        size_t frameIndex = 0;
        
        // Calculate image height needed for bins
        int imageHeight = getImageHeight();
        
        for (size_t pos = 0; pos + m_fftSize <= numSamples; pos += m_hopSize) {
            // Create frame image (NO METADATA)
            exr::Image image(m_imageWidth, imageHeight);
            image.clear();
            
            // Extract and window samples
            std::vector<double> leftFrame(m_fftSize);
            std::vector<double> rightFrame(m_fftSize);
            
            for (size_t i = 0; i < m_fftSize; ++i) {
                leftFrame[i] = audio.leftChannel[pos + i] * window[i];
                rightFrame[i] = audio.rightChannel[pos + i] * window[i];
            }
            
            // FFT both channels
            auto leftFFT = FFT::fft(leftFrame);
            auto rightFFT = FFT::fft(rightFrame);
            
            // Process each frequency bin
            for (size_t bin = 0; bin < m_numBins; ++bin) {
                double freq = frequencies[bin];
                
                // Get magnitude and phase
                double leftMag = std::abs(leftFFT[bin]) / (m_fftSize / 2);
                double rightMag = std::abs(rightFFT[bin]) / (m_fftSize / 2);
                double leftPhase = std::arg(leftFFT[bin]);
                double rightPhase = std::arg(rightFFT[bin]);
                
                double magnitude = (leftMag + rightMag) / 2.0;
                double phase = (leftPhase + rightPhase) / 2.0;
                
                // Calculate pan (0 = left, 0.5 = center, 1 = right)
                double pan = 0.5;
                double totalMag = leftMag + rightMag;
                if (totalMag > 1e-10) {
                    pan = rightMag / totalMag;  // 0 to 1
                }
                
                // Map to HSV
                HSV hsv;
                hsv.h = static_cast<float>(frequencyToHue(freq));
                hsv.s = static_cast<float>(phaseToSaturation(phase));
                hsv.v = static_cast<float>(amplitudeToValue(magnitude));
                
                // Only process bins with significant data
                if (hsv.v > 0.001f) {
                    // Convert to RGB
                    RGB rgb = hsvToRgb(hsv);
                    
                    // Calculate pixel position using bin packing scheme
                    int x, y;
                    binToPixel(bin, static_cast<float>(pan), x, y);
                    
                    if (y >= 0 && y < imageHeight) {
                        image.at(x, y) = exr::RGBA(rgb.r, rgb.g, rgb.b, 1.0f);
                    }
                }
            }
            
            // Save frame (no metadata file)
            std::ostringstream filename;
            filename << outputDir << "/frame_" << std::setfill('0') << std::setw(6) << frameIndex << ".exr";
            exr::writeEXR(filename.str(), image);
            
            frameIndex++;
        }
        
        return frameIndex;
    }
    
    // ========================================================================
    // Image Sequence to Audio (HUE-BASED FREQUENCY DETECTION)
    // Supports three phase modes:
    //   DATA  - Read phase directly from saturation (lossless round-trip)
    //   SMART - Hybrid: accumulate when static, blend when changed
    //   GEN   - Pure accumulation, saturation = modulation depth
    // ========================================================================
    
    AudioData imageSequenceToAudio(const std::string& inputDir) {
        // Find all EXR files
        std::vector<std::string> frameFiles;
        for (const auto& entry : fs::directory_iterator(inputDir)) {
            if (entry.path().extension() == ".exr") {
                frameFiles.push_back(entry.path().string());
            }
        }
        
        if (frameFiles.empty()) {
            throw std::runtime_error("No EXR files found in directory");
        }
        
        // Sort by filename
        std::sort(frameFiles.begin(), frameFiles.end());
        
        // Use fixed conventions (no metadata)
        uint32_t sampleRate = DEFAULT_SAMPLE_RATE;
        size_t fftSize = m_fftSize;
        size_t hopSize = m_hopSize;
        size_t numBins = m_numBins;
        size_t numFrames = frameFiles.size();
        
        // Frame duration in seconds
        double frameDuration = static_cast<double>(hopSize) / sampleRate;
        
        // Output buffer
        size_t outputLength = (numFrames - 1) * hopSize + fftSize;
        std::vector<double> leftChannel(outputLength, 0.0);
        std::vector<double> rightChannel(outputLength, 0.0);
        std::vector<double> windowSum(outputLength, 0.0);
        
        std::vector<double> window = createHannWindow(fftSize);
        
        // Persistent state for SMART and GEN modes
        // Per-bin: accumulated phase, previous saturation, previous value
        struct BinState {
            double accumulatedPhase = 0.0;
            float prevSaturation = -1.0f;  // -1 = no previous value
            float prevValue = 0.0f;
            double targetPhase = 0.0;      // For smooth blending
        };
        std::vector<BinState> binStates(numBins);
        
        // Process each frame
        for (size_t frameIdx = 0; frameIdx < numFrames; ++frameIdx) {
            exr::Image frame = exr::readEXR(frameFiles[frameIdx]);
            
            // Per-bin accumulators for this frame
            struct BinAccum {
                float maxValue = 0.0f;
                float saturationSum = 0.0f;  // Sum of (saturation * value) for averaging
                float valueSum = 0.0f;       // Sum of values for weighted average
                float panWeightedSum = 0.0f; // Sum of (pan * value) for weighted average
                double hueSum = 0.0;         // For frequency calculation
                int pixelCount = 0;
            };
            std::vector<BinAccum> binData(numBins);
            
            // Scan ALL pixels in the image
            for (int y = 0; y < frame.height; ++y) {
                for (int x = 0; x < frame.width; ++x) {
                    const exr::RGBA& px = frame.at(x, y);
                    
                    // Skip dark pixels
                    float brightness = (px.r + px.g + px.b) / 3.0f;
                    if (brightness < 0.001f) continue;
                    
                    // Convert to HSV
                    RGB rgb = {px.r, px.g, px.b};
                    HSV hsv = rgbToHsv(rgb);
                    
                    // Skip if value too low
                    if (hsv.v < 0.001f) continue;
                    
                    // Use HUE to determine frequency bin
                    size_t bin = hueToFrequencyBin(hsv.h, sampleRate);
                    
                    // Get pan from X position (normalized 0-1)
                    float pan = static_cast<float>(x) / static_cast<float>(frame.width - 1);
                    
                    // Accumulate data
                    BinAccum& acc = binData[bin];
                    
                    // Track maximum value
                    if (hsv.v > acc.maxValue) {
                        acc.maxValue = hsv.v;
                    }
                    
                    // Accumulate for weighted averages (weight by value)
                    acc.saturationSum += hsv.s * hsv.v;
                    acc.panWeightedSum += pan * hsv.v;
                    acc.valueSum += hsv.v;
                    acc.hueSum += hsv.h * hsv.v;
                    acc.pixelCount++;
                }
            }
            
            // Build spectrum from accumulated bin data
            std::vector<std::complex<double>> leftSpectrum(fftSize, {0.0, 0.0});
            std::vector<std::complex<double>> rightSpectrum(fftSize, {0.0, 0.0});
            
            for (size_t bin = 0; bin < numBins; ++bin) {
                const BinAccum& acc = binData[bin];
                BinState& state = binStates[bin];
                
                // Calculate frequency for this bin (for phase accumulation)
                double binFreq = static_cast<double>(bin) * sampleRate / fftSize;
                double phaseIncrement = 2.0 * M_PI * binFreq * frameDuration;
                
                if (acc.maxValue < 0.001f) {
                    // No signal in this bin - still advance accumulated phase
                    state.accumulatedPhase += phaseIncrement;
                    // Wrap phase to prevent overflow
                    while (state.accumulatedPhase > M_PI) state.accumulatedPhase -= 2.0 * M_PI;
                    while (state.accumulatedPhase < -M_PI) state.accumulatedPhase += 2.0 * M_PI;
                    continue;
                }
                
                // Use MAX value (not sum) to prevent clipping
                double magnitude = valueToAmplitude(acc.maxValue);
                
                // Weighted average saturation
                float avgSaturation = (acc.valueSum > 0.0f) ? 
                    (acc.saturationSum / acc.valueSum) : 0.5f;
                
                // Calculate phase based on mode
                double phase = 0.0;
                
                switch (m_phaseMode) {
                    case PhaseMode::DATA: {
                        // Direct read from saturation - lossless mode
                        phase = saturationToPhase(avgSaturation);
                        break;
                    }
                    
                    case PhaseMode::SMART: {
                        // Hybrid mode: accumulate when static, blend when changed
                        // Always advance accumulated phase
                        state.accumulatedPhase += phaseIncrement;
                        
                        // Check if saturation changed significantly
                        bool saturationChanged = (state.prevSaturation < 0) ||  // First frame
                            (std::abs(avgSaturation - state.prevSaturation) > 0.01f);
                        
                        if (saturationChanged && state.prevSaturation >= 0) {
                            // Saturation changed - set new target phase
                            double newTargetPhase = saturationToPhase(avgSaturation);
                            
                            // Find nearest equivalent phase to minimize jump
                            double phaseDiff = newTargetPhase - state.accumulatedPhase;
                            while (phaseDiff > M_PI) phaseDiff -= 2.0 * M_PI;
                            while (phaseDiff < -M_PI) phaseDiff += 2.0 * M_PI;
                            
                            state.targetPhase = state.accumulatedPhase + phaseDiff;
                        }
                        
                        // Blend accumulated phase toward target (if we have a target)
                        if (saturationChanged || state.prevSaturation < 0) {
                            // Smooth blend toward target phase
                            double diff = state.targetPhase - state.accumulatedPhase;
                            state.accumulatedPhase += diff * m_phaseBlendRate;
                        }
                        
                        // Use accumulated phase
                        phase = state.accumulatedPhase;
                        
                        // Update previous saturation
                        state.prevSaturation = avgSaturation;
                        break;
                    }
                    
                    case PhaseMode::GEN: {
                        // Generative mode: pure accumulation, saturation = modulation depth
                        state.accumulatedPhase += phaseIncrement;
                        
                        // Saturation controls phase modulation depth
                        // 0.5 = no modulation, 0/1 = max modulation (+/- π/4)
                        double modulationDepth = (avgSaturation - 0.5) * M_PI * 0.5;
                        
                        phase = state.accumulatedPhase + modulationDepth;
                        break;
                    }
                }
                
                // Wrap phase for safety
                while (phase > M_PI) phase -= 2.0 * M_PI;
                while (phase < -M_PI) phase += 2.0 * M_PI;
                
                // Update state
                state.prevValue = acc.maxValue;
                
                // Weighted average pan
                double pan = (acc.valueSum > 0.0f) ? 
                    static_cast<double>(acc.panWeightedSum / acc.valueSum) : 0.5;
                pan = std::clamp(pan, 0.0, 1.0);
                
                // Calculate L/R magnitudes from pan
                double leftMag = magnitude * (1.0 - pan);
                double rightMag = magnitude * pan;
                
                // Scale magnitude
                double scaledLeftMag = leftMag * (fftSize / 2);
                double scaledRightMag = rightMag * (fftSize / 2);
                
                // Create complex values
                leftSpectrum[bin] = std::polar(scaledLeftMag, phase);
                rightSpectrum[bin] = std::polar(scaledRightMag, phase);
                
                // Mirror for negative frequencies
                if (bin > 0 && bin < numBins - 1) {
                    leftSpectrum[fftSize - bin] = std::conj(leftSpectrum[bin]);
                    rightSpectrum[fftSize - bin] = std::conj(rightSpectrum[bin]);
                }
            }
            
            // IFFT
            auto leftSamples = FFT::ifft(leftSpectrum);
            auto rightSamples = FFT::ifft(rightSpectrum);
            
            // Overlap-add
            size_t outPos = frameIdx * hopSize;
            for (size_t i = 0; i < fftSize && outPos + i < outputLength; ++i) {
                leftChannel[outPos + i] += leftSamples[i] * window[i];
                rightChannel[outPos + i] += rightSamples[i] * window[i];
                windowSum[outPos + i] += window[i] * window[i];
            }
        }
        
        // Normalize
        for (size_t i = 0; i < outputLength; ++i) {
            if (windowSum[i] > 1e-10) {
                leftChannel[i] /= windowSum[i];
                rightChannel[i] /= windowSum[i];
            }
        }
        
        AudioData audio;
        audio.sampleRate = sampleRate;
        audio.bitsPerSample = 16;
        audio.numChannels = 2;
        audio.leftChannel = std::move(leftChannel);
        audio.rightChannel = std::move(rightChannel);
        audio.totalSamples = outputLength;
        audio.duration = static_cast<double>(outputLength) / sampleRate;
        
        return audio;
    }
    
    // ========================================================================
    // Frame-by-frame processing (for realtime)
    // ========================================================================
    
    FrameData processAudioFrame(const double* leftSamples, const double* rightSamples, 
                                size_t frameIndex, uint32_t sampleRate) {
        std::vector<double> window = createHannWindow(m_fftSize);
        std::vector<double> frequencies = FFT::frequencyBins(m_fftSize, sampleRate);
        
        // Window samples
        std::vector<double> leftFrame(m_fftSize);
        std::vector<double> rightFrame(m_fftSize);
        
        for (size_t i = 0; i < m_fftSize; ++i) {
            leftFrame[i] = leftSamples[i] * window[i];
            rightFrame[i] = rightSamples[i] * window[i];
        }
        
        // FFT
        auto leftFFT = FFT::fft(leftFrame);
        auto rightFFT = FFT::fft(rightFrame);
        
        FrameData frame;
        frame.frameIndex = frameIndex;
        frame.bins.reserve(m_numBins);
        
        for (size_t bin = 0; bin < m_numBins; ++bin) {
            double freq = frequencies[bin];
            
            double leftMag = std::abs(leftFFT[bin]) / (m_fftSize / 2);
            double rightMag = std::abs(rightFFT[bin]) / (m_fftSize / 2);
            double leftPhase = std::arg(leftFFT[bin]);
            double rightPhase = std::arg(rightFFT[bin]);
            
            double magnitude = (leftMag + rightMag) / 2.0;
            double phase = (leftPhase + rightPhase) / 2.0;
            
            double pan = 0.5;
            double totalMag = leftMag + rightMag;
            if (totalMag > 1e-10) {
                pan = rightMag / totalMag;
            }
            
            BinData binData;
            binData.binIndex = bin;
            binData.pan = static_cast<float>(pan);
            binData.hue = static_cast<float>(frequencyToHue(freq));
            binData.saturation = static_cast<float>(phaseToSaturation(phase));
            binData.value = static_cast<float>(amplitudeToValue(magnitude));
            
            frame.bins.push_back(binData);
        }
        
        return frame;
    }
    
    exr::Image frameToImage(const FrameData& frame) {
        int imageHeight = getImageHeight();
        
        exr::Image image(m_imageWidth, imageHeight);
        image.clear();
        
        for (const auto& bin : frame.bins) {
            if (!bin.hasData()) continue;
            
            HSV hsv = {bin.hue, bin.saturation, bin.value};
            RGB rgb = hsvToRgb(hsv);
            
            int x, y;
            binToPixel(bin.binIndex, bin.pan, x, y);
            
            if (y < imageHeight) {
                image.at(x, y) = exr::RGBA(rgb.r, rgb.g, rgb.b, 1.0f);
            }
        }
        
        return image;
    }
    
    size_t getFFTSize() const { return m_fftSize; }
    size_t getHopSize() const { return m_hopSize; }
    size_t getNumBins() const { return m_numBins; }
    
    // Phase mode settings
    void setPhaseMode(PhaseMode mode) { m_phaseMode = mode; }
    PhaseMode getPhaseMode() const { return m_phaseMode; }
    void setPhaseBlendRate(float rate) { m_phaseBlendRate = std::clamp(rate, 0.01f, 1.0f); }
    float getPhaseBlendRate() const { return m_phaseBlendRate; }
    
    // Get mode name for display
    static const char* phaseModeName(PhaseMode mode) {
        switch (mode) {
            case PhaseMode::DATA: return "data";
            case PhaseMode::SMART: return "smart";
            case PhaseMode::GEN: return "gen";
            default: return "unknown";
        }
    }

private:
    size_t m_fftSize;
    size_t m_hopSize;
    size_t m_numBins;
    int m_imageWidth;
    int m_binsPerRow;
    int m_sectionWidth;
    
    // Phase mode settings
    PhaseMode m_phaseMode = PhaseMode::SMART;  // Default to smart mode
    float m_phaseBlendRate = 0.15f;  // How fast to blend toward new phase (0.01=slow, 1.0=instant)
    
    std::vector<double> createHannWindow(size_t size) {
        std::vector<double> window(size);
        for (size_t i = 0; i < size; ++i) {
            window[i] = 0.5 * (1.0 - std::cos(2.0 * M_PI * i / (size - 1)));
        }
        return window;
    }
    
    // Frequency to Hue (log scale, 20Hz-20kHz -> 0-1)
    double frequencyToHue(double freq) {
        const double minFreq = 20.0;
        const double maxFreq = 20000.0;
        
        freq = std::clamp(freq, minFreq, maxFreq);
        double logMin = std::log10(minFreq);
        double logMax = std::log10(maxFreq);
        double logFreq = std::log10(freq);
        
        return std::clamp((logFreq - logMin) / (logMax - logMin), 0.0, 1.0);
    }
    
    double hueToFrequency(double hue) {
        const double minFreq = 20.0;
        const double maxFreq = 20000.0;
        
        double normalized = std::clamp(hue, 0.0, 1.0);
        double logMin = std::log10(minFreq);
        double logMax = std::log10(maxFreq);
        double logFreq = logMin + normalized * (logMax - logMin);
        
        return std::pow(10.0, logFreq);
    }
    
    // Convert hue to frequency bin index (for reconstruction)
    size_t hueToFrequencyBin(double hue, uint32_t sampleRate) {
        double freq = hueToFrequency(hue);
        // bin = freq * fftSize / sampleRate
        double binFloat = freq * m_fftSize / sampleRate;
        size_t bin = static_cast<size_t>(std::round(binFloat));
        return std::clamp(bin, size_t(0), m_numBins - 1);
    }
    
    // Phase to Saturation (-π to +π -> 0 to 1)
    double phaseToSaturation(double phase) {
        return std::clamp((phase + M_PI) / (2.0 * M_PI), 0.0, 1.0);
    }
    
    double saturationToPhase(double saturation) {
        return std::clamp(saturation, 0.0, 1.0) * 2.0 * M_PI - M_PI;
    }
    
    // Amplitude to Value (dB scale, -80dB to 0dB -> 0 to 1)
    double amplitudeToValue(double amplitude) {
        if (amplitude < 1e-10) return 0.0;
        double db = 20.0 * std::log10(amplitude);
        return std::clamp((db + 80.0) / 80.0, 0.0, 1.0);
    }
    
    double valueToAmplitude(double value) {
        value = std::clamp(value, 0.0, 1.0);
        if (value < 0.001) return 0.0;
        double db = value * 80.0 - 80.0;
        return std::pow(10.0, db / 20.0);
    }
};
