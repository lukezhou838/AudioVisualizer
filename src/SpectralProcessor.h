#pragma once

#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Spectral frame - float pixel data for Spout transmission (32-bit float RGBA)
struct SpectralFrame
{
    std::vector<float> pixels;  // RGBA format, 32-bit float per channel
    int width = 0;
    int height = 0;
    
    void resize(int w, int h)
    {
        width = w;
        height = h;
        pixels.resize(w * h * 4, 0.0f);
    }
    
    void setPixel(int x, int y, float r, float g, float b, float a = 1.0f)
    {
        if (x >= 0 && x < width && y >= 0 && y < height)
        {
            size_t idx = (y * width + x) * 4;
            pixels[idx] = r;
            pixels[idx + 1] = g;
            pixels[idx + 2] = b;
            pixels[idx + 3] = a;
        }
    }
    
    void getPixel(int x, int y, float& r, float& g, float& b, float& a) const
    {
        if (x >= 0 && x < width && y >= 0 && y < height)
        {
            size_t idx = (y * width + x) * 4;
            r = pixels[idx];
            g = pixels[idx + 1];
            b = pixels[idx + 2];
            a = pixels[idx + 3];
        }
    }
};

// FFT implementation (radix-2 Cooley-Tukey)
class FFT
{
public:
    static void forward(std::vector<std::complex<float>>& data)
    {
        const size_t n = data.size();
        if (n <= 1) return;
        
        // Bit-reversal permutation
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            
            if (i < j)
                std::swap(data[i], data[j]);
        }
        
        // Cooley-Tukey
        for (size_t len = 2; len <= n; len <<= 1)
        {
            float theta = -2.0f * static_cast<float>(M_PI) / len;
            std::complex<float> wn(std::cos(theta), std::sin(theta));
            
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w(1.0f, 0.0f);
                for (size_t j = 0; j < len / 2; ++j)
                {
                    auto u = data[i + j];
                    auto t = w * data[i + j + len / 2];
                    data[i + j] = u + t;
                    data[i + j + len / 2] = u - t;
                    w *= wn;
                }
            }
        }
    }
    
    static void inverse(std::vector<std::complex<float>>& data)
    {
        // Conjugate
        for (auto& x : data)
            x = std::conj(x);
        
        // Forward FFT
        forward(data);
        
        // Conjugate and scale
        const float scale = 1.0f / data.size();
        for (auto& x : data)
            x = std::conj(x) * scale;
    }
};

// Spectral processor - handles FFT analysis and synthesis
class SpectralProcessor
{
public:
    static constexpr size_t DEFAULT_FFT_SIZE = 4096;
    static constexpr size_t DEFAULT_HOP_SIZE = 1024;
    
    SpectralProcessor() = default;
    
    void prepare(double sampleRate, int blockSize, int imageSize, int hopSize)
    {
        m_sampleRate = sampleRate;
        m_fftSize = DEFAULT_FFT_SIZE;
        m_hopSize = hopSize;
        m_numBins = m_fftSize / 2;
        m_imageSize = imageSize;
        
        // Calculate bins per row
        m_binsPerRow = static_cast<int>((m_numBins + imageSize - 1) / imageSize);
        // Round up to power of 2
        int valid[] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048};
        for (int v : valid)
        {
            if (v >= m_binsPerRow)
            {
                m_binsPerRow = v;
                break;
            }
        }
        
        // Create Hann window
        m_window.resize(m_fftSize);
        for (size_t i = 0; i < m_fftSize; ++i)
        {
            m_window[i] = 0.5f * (1.0f - std::cos(2.0f * static_cast<float>(M_PI) * i / (m_fftSize - 1)));
        }
        
        // Input/output buffers
        m_inputBuffer.resize(m_fftSize, 0.0f);
        m_inputBufferR.resize(m_fftSize, 0.0f);
        m_outputBuffer.resize(m_fftSize * 2, 0.0f);
        m_outputBufferR.resize(m_fftSize * 2, 0.0f);
        m_windowSum.resize(m_fftSize * 2, 0.0f);
        
        m_inputWritePos = 0;
        m_outputReadPos = 0;
        m_samplesUntilNextFrame = m_hopSize;
        m_frameReady = false;
        
        // Frame buffer
        m_currentFrame.resize(m_imageSize, m_imageSize);
        m_processedFrame.resize(m_imageSize, m_imageSize);
    }
    
    void pushSample(float left, float right)
    {
        // Add to circular input buffer
        m_inputBuffer[m_inputWritePos] = left;
        m_inputBufferR[m_inputWritePos] = right;
        m_inputWritePos = (m_inputWritePos + 1) % m_fftSize;
        
        // Check if we should process a new frame
        m_samplesUntilNextFrame--;
        if (m_samplesUntilNextFrame <= 0)
        {
            processFrame();
            m_samplesUntilNextFrame = m_hopSize;
            m_frameReady = true;
        }
    }
    
    void popSample(float& left, float& right)
    {
        // Read from output buffer with normalization
        float norm = m_windowSum[m_outputReadPos];
        if (norm > 1e-6f)
        {
            left = m_outputBuffer[m_outputReadPos] / norm;
            right = m_outputBufferR[m_outputReadPos] / norm;
        }
        else
        {
            left = 0.0f;
            right = 0.0f;
        }
        
        // Clear the read position for next overlap-add
        m_outputBuffer[m_outputReadPos] = 0.0f;
        m_outputBufferR[m_outputReadPos] = 0.0f;
        m_windowSum[m_outputReadPos] = 0.0f;
        
        m_outputReadPos = (m_outputReadPos + 1) % (m_fftSize * 2);
    }
    
    bool isFrameReady() const { return m_frameReady; }
    
    SpectralFrame getFrame()
    {
        m_frameReady = false;
        return m_currentFrame;
    }
    
    void setProcessedFrame(const SpectralFrame& frame)
    {
        m_processedFrame = frame;
        synthesizeFromFrame();
    }

private:
    void processFrame()
    {
        // Copy input to FFT buffer (with window)
        std::vector<std::complex<float>> fftLeft(m_fftSize);
        std::vector<std::complex<float>> fftRight(m_fftSize);
        
        for (size_t i = 0; i < m_fftSize; ++i)
        {
            size_t idx = (m_inputWritePos + i) % m_fftSize;
            fftLeft[i] = m_inputBuffer[idx] * m_window[i];
            fftRight[i] = m_inputBufferR[idx] * m_window[i];
        }
        
        // Forward FFT
        FFT::forward(fftLeft);
        FFT::forward(fftRight);
        
        // Convert to image (HSV encoding)
        encodeToImage(fftLeft, fftRight);
    }
    
    void encodeToImage(const std::vector<std::complex<float>>& fftLeft,
                       const std::vector<std::complex<float>>& fftRight)
    {
        // Clear image
        std::fill(m_currentFrame.pixels.begin(), m_currentFrame.pixels.end(), 0.0f);
        
        for (size_t bin = 0; bin < m_numBins; ++bin)
        {
            float magL = std::abs(fftLeft[bin]);
            float magR = std::abs(fftRight[bin]);
            float phaseL = std::arg(fftLeft[bin]);
            
            // Combined magnitude and pan
            float magnitude = magL + magR;
            float pan = (magnitude > 1e-10f) ? magR / magnitude : 0.5f;
            
            // Skip silent bins
            if (magnitude < 1e-6f) continue;
            
            // Frequency to hue (log scale 20Hz-20kHz -> 0-1)
            float freq = static_cast<float>(bin) * m_sampleRate / m_fftSize;
            float hue = frequencyToHue(freq);
            
            // Phase to saturation (-π to +π -> 0 to 1)
            float saturation = (phaseL + static_cast<float>(M_PI)) / (2.0f * static_cast<float>(M_PI));
            
            // Amplitude to value (dB scale)
            float value = amplitudeToValue(magnitude / m_fftSize);
            
            // Convert HSV to RGB
            float r, g, b;
            hsvToRgb(hue, saturation, value, r, g, b);
            
            // Calculate pixel position
            int x, y;
            binToPixel(bin, pan, x, y);
            
            if (x >= 0 && x < m_imageSize && y >= 0 && y < m_imageSize)
            {
                // Store as float (0-1 range) for 32-bit float Spout transmission
                m_currentFrame.setPixel(x, y, r, g, b, 1.0f);
            }
        }
    }
    
    void synthesizeFromFrame()
    {
        // Decode image back to spectrum
        std::vector<std::complex<float>> fftLeft(m_fftSize, {0.0f, 0.0f});
        std::vector<std::complex<float>> fftRight(m_fftSize, {0.0f, 0.0f});
        
        decodeFromImage(fftLeft, fftRight);
        
        // Inverse FFT
        FFT::inverse(fftLeft);
        FFT::inverse(fftRight);
        
        // Overlap-add to output buffer
        size_t writePos = m_outputReadPos;
        for (size_t i = 0; i < m_fftSize; ++i)
        {
            size_t idx = (writePos + i) % (m_fftSize * 2);
            m_outputBuffer[idx] += fftLeft[i].real() * m_window[i];
            m_outputBufferR[idx] += fftRight[i].real() * m_window[i];
            m_windowSum[idx] += m_window[i] * m_window[i];
        }
    }
    
    void decodeFromImage(std::vector<std::complex<float>>& fftLeft,
                         std::vector<std::complex<float>>& fftRight)
    {
        // Per-bin accumulators
        struct BinAccum
        {
            float maxValue = 0.0f;
            float saturationSum = 0.0f;
            float valueSum = 0.0f;
            float panWeightedSum = 0.0f;
        };
        std::vector<BinAccum> binData(m_numBins);
        
        // Scan all pixels
        for (int y = 0; y < m_processedFrame.height; ++y)
        {
            for (int x = 0; x < m_processedFrame.width; ++x)
            {
                float r, g, b, a;
                m_processedFrame.getPixel(x, y, r, g, b, a);
                
                // Skip dark pixels
                float brightness = (r + g + b) / 3.0f;
                if (brightness < 0.001f) continue;
                
                // RGB to HSV
                float h, s, v;
                rgbToHsv(r, g, b, h, s, v);
                
                if (v < 0.001f) continue;
                
                // Hue to frequency bin
                size_t bin = hueToFrequencyBin(h);
                
                // Pan from X position
                float pan = static_cast<float>(x) / static_cast<float>(m_processedFrame.width - 1);
                
                // Accumulate
                BinAccum& acc = binData[bin];
                if (v > acc.maxValue) acc.maxValue = v;
                acc.saturationSum += s * v;
                acc.panWeightedSum += pan * v;
                acc.valueSum += v;
            }
        }
        
        // Build spectrum from accumulated data
        for (size_t bin = 0; bin < m_numBins; ++bin)
        {
            const BinAccum& acc = binData[bin];
            
            if (acc.maxValue < 0.001f) continue;
            
            // Convert value back to magnitude
            float magnitude = valueToAmplitude(acc.maxValue);
            
            // Weighted average saturation -> phase
            float avgSaturation = (acc.valueSum > 0.0f) ?
                (acc.saturationSum / acc.valueSum) : 0.5f;
            float phase = saturationToPhase(avgSaturation);
            
            // Weighted average pan
            float pan = (acc.valueSum > 0.0f) ?
                (acc.panWeightedSum / acc.valueSum) : 0.5f;
            pan = std::clamp(pan, 0.0f, 1.0f);
            
            // Calculate L/R magnitudes
            float leftMag = magnitude * (1.0f - pan) * (m_fftSize / 2);
            float rightMag = magnitude * pan * (m_fftSize / 2);
            
            // Create complex values
            fftLeft[bin] = std::polar(leftMag, phase);
            fftRight[bin] = std::polar(rightMag, phase);
            
            // Mirror for negative frequencies
            if (bin > 0 && bin < m_numBins - 1)
            {
                fftLeft[m_fftSize - bin] = std::conj(fftLeft[bin]);
                fftRight[m_fftSize - bin] = std::conj(fftRight[bin]);
            }
        }
    }
    
    // Conversion functions
    float frequencyToHue(float freq) const
    {
        const float minFreq = 20.0f;
        const float maxFreq = 20000.0f;
        
        freq = std::clamp(freq, minFreq, maxFreq);
        float logMin = std::log10(minFreq);
        float logMax = std::log10(maxFreq);
        float logFreq = std::log10(freq);
        
        return (logFreq - logMin) / (logMax - logMin);
    }
    
    size_t hueToFrequencyBin(float hue) const
    {
        const float minFreq = 20.0f;
        const float maxFreq = 20000.0f;
        
        hue = std::clamp(hue, 0.0f, 1.0f);
        float logMin = std::log10(minFreq);
        float logMax = std::log10(maxFreq);
        float logFreq = logMin + hue * (logMax - logMin);
        float freq = std::pow(10.0f, logFreq);
        
        float binFloat = freq * m_fftSize / m_sampleRate;
        size_t bin = static_cast<size_t>(std::round(binFloat));
        return std::clamp(bin, size_t(0), m_numBins - 1);
    }
    
    float amplitudeToValue(float amplitude) const
    {
        if (amplitude < 1e-10f) return 0.0f;
        float db = 20.0f * std::log10(amplitude);
        return std::clamp((db + 80.0f) / 80.0f, 0.0f, 1.0f);
    }
    
    float valueToAmplitude(float value) const
    {
        if (value < 0.001f) return 0.0f;
        float db = value * 80.0f - 80.0f;
        return std::pow(10.0f, db / 20.0f);
    }
    
    float saturationToPhase(float saturation) const
    {
        return std::clamp(saturation, 0.0f, 1.0f) * 2.0f * static_cast<float>(M_PI) - static_cast<float>(M_PI);
    }
    
    void binToPixel(size_t binIndex, float pan, int& outX, int& outY) const
    {
        int imageHeight = m_imageSize;
        int row = static_cast<int>(binIndex / m_binsPerRow);
        outY = imageHeight - 1 - row;
        
        int binOffset = static_cast<int>(binIndex % m_binsPerRow);
        int sectionWidth = m_imageSize / m_binsPerRow;
        int panX = static_cast<int>(pan * (sectionWidth - 1));
        panX = std::clamp(panX, 0, sectionWidth - 1);
        outX = panX * m_binsPerRow + binOffset;
    }
    
    void hsvToRgb(float h, float s, float v, float& r, float& g, float& b) const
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
    
    void rgbToHsv(float r, float g, float b, float& h, float& s, float& v) const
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
    
    // Parameters
    double m_sampleRate = 44100.0;
    size_t m_fftSize = DEFAULT_FFT_SIZE;
    size_t m_hopSize = DEFAULT_HOP_SIZE;
    size_t m_numBins = DEFAULT_FFT_SIZE / 2;
    int m_imageSize = 256;
    int m_binsPerRow = 8;
    
    // Window
    std::vector<float> m_window;
    
    // Circular buffers
    std::vector<float> m_inputBuffer;
    std::vector<float> m_inputBufferR;
    std::vector<float> m_outputBuffer;
    std::vector<float> m_outputBufferR;
    std::vector<float> m_windowSum;
    
    size_t m_inputWritePos = 0;
    size_t m_outputReadPos = 0;
    int m_samplesUntilNextFrame = 0;
    bool m_frameReady = false;
    
    // Frames
    SpectralFrame m_currentFrame;
    SpectralFrame m_processedFrame;
};
