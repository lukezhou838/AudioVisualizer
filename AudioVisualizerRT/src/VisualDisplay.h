#pragma once

#include "Types.h"
#include <memory>
#include <functional>
#include <vector>
#include <string>

// Forward declarations
struct GLFWwindow;

namespace avrt {

/*
 * OPTIMAL PARAMETER GUIDE FOR LOSSLESS AUDIO-VISUAL-AUDIO CONVERSION
 * ==================================================================
 * 
 * Key Relationships:
 * - numBins = FFT_SIZE / 2 + 1
 * - requiredRows = ceil(numBins / binsPerRow)
 * - visualFrameRate = sampleRate / hopSize
 * - freqResolution = sampleRate / FFT_SIZE (Hz per bin)
 * - timeResolution = hopSize / sampleRate * 1000 (ms per frame)
 * 
 * CONSTRAINTS:
 * 1. imageWidth MUST be divisible by binsPerRow
 * 2. imageHeight MUST be >= requiredRows
 * 3. hopSize should be <= FFT_SIZE for proper overlap (50-75% overlap recommended)
 * 
 * RECOMMENDED PRESETS (for 48kHz sample rate):
 * 
 * HIGH QUALITY (best frequency resolution):
 *   FFT=4096, Hop=1024, Image=512x512, binsPerRow=8
 *   → 2049 bins, 257 rows needed, 11.7Hz resolution, 46.9fps, 21.3ms/frame
 * 
 * BALANCED (good for 60fps TD):
 *   FFT=2048, Hop=800*, Image=512x512, binsPerRow=8  
 *   → 1025 bins, 129 rows needed, 23.4Hz resolution, 60fps, 16.7ms/frame
 *   *Note: 800 not power of 2, use 1024 for 46.9fps or 512 for 93.75fps
 * 
 * LOW LATENCY (minimal delay):
 *   FFT=1024, Hop=256, Image=256x256, binsPerRow=8
 *   → 513 bins, 65 rows needed, 46.9Hz resolution, 187.5fps, 5.3ms/frame
 */

// GUI callback for parameter changes
struct GUIState {
    // FFT Parameters - OPTIMAL: FFT=4096 (index 4), Hop=1024 (index 2)
    int fftSizeIndex = 4;        // Index into fftSizes array (default 4096)
    int hopSizeIndex = 2;        // Index into hopSizes array (default 1024)
    int windowFunction = 0;      // 0=Hann (best for spectral analysis), 1=Hamming, 2=Blackman, 3=Kaiser
    
    // Image Size - OPTIMAL: 512x512 (index 3) for FFT=4096 with binsPerRow=8
    int imageSizeIndex = 3;      // Index into imageSizes array (default 512)
    
    // Encoding Parameters - OPTIMAL: binsPerRow=8 (index 3)
    // binsPerRow determines how many frequency bins share each row
    // Higher = more compact image but less pan resolution
    // Lower = more rows needed but better stereo separation
    int binsPerRowIndex = 3;     // Index into bprLabels (1,2,4,8,16,32,64,128) - default 8
    float frequencyMin = 20.0f;
    float frequencyMax = 20000.0f;
    float minDb = -80.0f;        // dB floor for amplitude (lower = more dynamic range)
    bool useLogFrequency = true; // Log scale matches human hearing perception
    
    // Smoothing
    float attackSmoothing = 0.1f;
    float releaseSmoothing = 0.3f;
    
    // Audio Devices
    int selectedInputDevice = -1;   // -1 = default
    int selectedOutputDevice = -1;  // -1 = default
    std::vector<AudioDeviceInfo> inputDevices;
    std::vector<AudioDeviceInfo> outputDevices;
    bool audioDeviceChanged = false;
    
    // Audio Gain
    float inputGain = 1.0f;
    float outputGain = 1.0f;
    bool bypassProcessing = false;
    
    // Transport
    char spoutSendName[64] = "AudioVisualizerRT";
    char spoutReceiveName[64] = "AudioVisualizerRT_Return";
    bool spoutSenderActive = false;
    bool spoutReceiverActive = false;
    
    // Display
    bool showSendPreview = true;
    bool showReceivePreview = true;
    
    // Status (read-only)
    float cpuLoad = 0.0f;
    float fftTimeMs = 0.0f;
    float frameRate = 0.0f;
    uint64_t framesSent = 0;
    uint64_t framesReceived = 0;
    float inputLevelL = 0.0f;
    float inputLevelR = 0.0f;
    int sampleRate = 44100;
    
    // Change flags
    bool parametersChanged = false;
    bool settingsNeedRestart = false;  // For FFT/image size changes
    
    // Helper to get actual FFT size
    int getFFTSize() const {
        static const int fftSizes[] = {256, 512, 1024, 2048, 4096, 8192};
        if (fftSizeIndex >= 0 && fftSizeIndex < 6) return fftSizes[fftSizeIndex];
        return 4096;
    }
    
    // Helper to get actual hop size
    int getHopSize() const {
        static const int hopSizes[] = {256, 512, 1024, 2048, 4096};
        if (hopSizeIndex >= 0 && hopSizeIndex < 5) return hopSizes[hopSizeIndex];
        return 1024;
    }
    
    // Helper to get actual image size
    int getImageSize() const {
        static const int imageSizes[] = {64, 128, 256, 512, 1024};
        if (imageSizeIndex >= 0 && imageSizeIndex < 5) return imageSizes[imageSizeIndex];
        return 256;
    }
    
    // Helper to get actual binsPerRow value
    int getBinsPerRow() const {
        static const int bprValues[] = {1, 2, 4, 8, 16, 32, 64, 128};
        if (binsPerRowIndex >= 0 && binsPerRowIndex < 8) return bprValues[binsPerRowIndex];
        return 2;
    }
    
    // Calculate frame rate from sample rate and hop size
    float calculateFrameRate() const {
        return static_cast<float>(sampleRate) / static_cast<float>(getHopSize());
    }
};

class VisualDisplay {
public:
    VisualDisplay();
    ~VisualDisplay();
    
    // Initialize the display window
    bool initialize(int width, int height, const char* title);
    void shutdown();
    
    // Update display with new frame
    void updateSendFrame(const VisualFrame& frame);
    void updateReceiveFrame(const VisualFrame& frame);
    
    // Update input levels for meters
    void updateInputLevels(float leftLevel, float rightLevel);
    
    // Update status info
    void updateStatus(float cpuLoad, float fftTimeMs, uint64_t framesSent, uint64_t framesReceived);
    
    // Render (call each frame)
    void render();
    
    // Check if window should close
    bool shouldClose() const;
    
    // Toggle displays
    void setShowSendDisplay(bool show) { m_showSend = show; m_guiState.showSendPreview = show; }
    void setShowReceiveDisplay(bool show) { m_showReceive = show; m_guiState.showReceivePreview = show; }
    bool getShowSendDisplay() const { return m_showSend; }
    bool getShowReceiveDisplay() const { return m_showReceive; }
    
    // Process events
    void pollEvents();
    
    // Get/Set GUI state
    GUIState& getGUIState() { return m_guiState; }
    const GUIState& getGUIState() const { return m_guiState; }
    
    // Check if parameters have changed (and reset flag)
    bool hasParametersChanged() { 
        bool changed = m_guiState.parametersChanged; 
        m_guiState.parametersChanged = false; 
        return changed; 
    }

private:
    void createTexture(unsigned int& textureId, int width, int height);
    void updateTexture(unsigned int textureId, const VisualFrame& frame);
    void renderQuad(unsigned int textureId, float x, float y, float w, float h);
    bool createShaderProgram();
    void createQuadBuffers();
    void renderGUI();
    
    GLFWwindow* m_window = nullptr;
    int m_windowWidth = 800;
    int m_windowHeight = 600;
    
    unsigned int m_sendTextureId = 0;
    unsigned int m_receiveTextureId = 0;
    
    // Modern OpenGL resources
    unsigned int m_shaderProgram = 0;
    unsigned int m_quadVAO = 0;
    unsigned int m_quadVBO = 0;
    int m_transformLoc = -1;
    
    int m_frameWidth = 256;
    int m_frameHeight = 256;
    
    bool m_showSend = true;
    bool m_showReceive = true;
    bool m_initialized = false;
    
    // GUI state
    GUIState m_guiState;
};

} // namespace avrt
