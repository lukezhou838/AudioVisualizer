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
    float minDb = -120.0f;       // dB floor for amplitude (matches 24-bit WAV dynamic range)
    bool useLogFrequency = true; // Log scale for hue mapping (matches human hearing perception)
    bool useLogYMapping = false; // Log Y for perceptual visualization (encode layout only, does NOT affect decode)
    
    // Decode Options
    bool usePixelCountWeighting = false;  // Pixel-count-weighted amplitude scaling
    float pixelCountExponent = 0.5f;      // 0.0=none, 0.5=sqrt (recommended), 1.0=linear
    bool isExternalSource = false;        // true = TD visuals (no x2 multiplier)
    
    // Smoothing (0 = instant/lossless, higher = smoother but adds temporal artifacts)
    float attackSmoothing = 0.0f;   // 0 for lossless codec
    float releaseSmoothing = 0.0f;  // 0 for lossless codec
    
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
    
    // Advanced Processing Options
    bool useMultiResolution = false;  // Multi-resolution FFT (different sizes per band)
    bool usePhaseVocoder = false;     // Phase vocoder OFF by default (can cause warble on sustained tones)
    bool processingOptionsChanged = false;  // Flag to reinitialize processors
    
    // Output Limiter
    int limiterMode = 1;              // 0=None, 1=SoftClip, 2=TapeSaturation, 3=AnalogWarmth, 4=Lookahead
    float limiterThreshold = 0.8f;    // Compression onset threshold (0.1-1.0)
    bool limiterChanged = false;      // Flag to update SpectralProcessor
    
    // Transport
    char spoutSendName[64] = "AudioVisualizerRT-Review";
    char spoutReceiveName[64] = "AudioVisualizerRT-Review_Return";
    char pendingSpoutSendName[64] = "AudioVisualizerRT-Review";       // Pending name for Apply button
    char pendingSpoutReceiveName[64] = "AudioVisualizerRT-Review_Return"; // Pending name for Apply button
    bool spoutNamesChanged = false;  // Flag to trigger Spout reinitialization
    bool spoutSenderActive = false;
    bool spoutReceiverActive = false;
    
    // Display
    bool showSendPreview = true;
    bool showReceivePreview = true;
    
    // UI Scaling
    float uiScale = 1.0f;          // User adjustable scale (0.5 to 2.0)
    float dpiScale = 1.0f;         // System DPI scale (read-only)
    float windowScale = 1.0f;      // Window size-based scale (read-only)
    float effectiveScale = 1.0f;   // Combined scale: uiScale * dpiScale * windowScale
    int windowWidth = 1260;        // Current window size
    int windowHeight = 740;
    bool scaleChanged = false;     // Flag to trigger font rebuild
    bool autoScaleWithWindow = true; // Auto-scale UI with window resize
    
    // Status (read-only)
    float cpuLoad = 0.0f;
    float fftTimeMs = 0.0f;
    float frameRate = 0.0f;
    uint64_t framesSent = 0;
    uint64_t framesReceived = 0;
    float inputLevelL = 0.0f;
    float inputLevelR = 0.0f;
    int sampleRate = 44100;
    
    // ========================================================================
    // EXTENDED DIAGNOSTIC METRICS (for comprehensive monitoring)
    // ========================================================================
    
    // Audio Input Metrics
    float inputPeakL = 0.0f;        // Peak amplitude left (0-1+)
    float inputPeakR = 0.0f;        // Peak amplitude right (0-1+)
    float inputPeakDb = -120.0f;    // Peak in dB
    bool inputClipped = false;       // Clipping occurred
    float inputClipAmount = 0.0f;   // Amount over 1.0
    float inputDominantFreq = 0.0f; // Dominant frequency Hz
    float inputDominantHue = 0.0f;  // Hue of dominant freq (0-1)
    
    // Audio Output Metrics
    float outputPeakL = 0.0f;
    float outputPeakR = 0.0f;
    float outputPeakDb = -120.0f;
    bool outputClipped = false;
    float outputClipAmount = 0.0f;
    float outputDominantFreq = 0.0f;
    float outputDominantHue = 0.0f;
    
    // Spectral Metrics
    int nonZeroBins = 0;
    float maxMagnitude = 0.0f;
    float spectralCentroid = 0.0f;
    
    // Encoding/Spout Metrics
    float sentDominantHue = 0.0f;
    float sentDominantSaturation = 0.0f;
    float receivedDominantHue = 0.0f;
    float receivedDominantSaturation = 0.0f;
    
    // Buffer/Frame Metrics
    int inputRingLevel = 0;
    int outputRingLevel = 0;
    int underrunCount = 0;
    int overrunCount = 0;
    int framesSkipped = 0;
    int framesDuplicated = 0;
    int phaseJumps = 0;
    
    // Diagnostic checkpoint values (for debugging saturation issues)
    float diagInputPeakBeforeFFT = 0.0f;
    float diagRawMagnitudeMax = 0.0f;
    float diagNormalizedMagnitudeMax = 0.0f;
    float diagMaxSaturation = 0.0f;
    
    // Logging control
    bool loggingEnabled = false;
    bool loggingStateChanged = false;  // Flag when logging toggled
    std::string currentLogFile;
    
    // Output level meters (matching input)
    float outputLevelL = 0.0f;
    float outputLevelR = 0.0f;
    
    // Timing metrics
    float encodeTimeMs = 0.0f;
    float transportTimeMs = 0.0f;
    float multiResTimeMs = 0.0f;      // MultiResolutionFFT processing time
    bool multiResEnabled = false;      // Whether MultiResFFT is active
    
    // Buffer status
    int audioBufferUsed = 0;
    int audioBufferSize = 4096;
    int frameBufferUsed = 0;
    int frameBufferSize = 4;
    
    // Grid overlay for send preview
    bool showFrequencyGrid = false;
    
    // TD Clipping Prevention
    bool enableSoftClip = false;     // Soft-clip values approaching 1.0
    float softClipThreshold = 0.95f; // Start compressing at this level
    float headroomWarning = 0.0f;    // How close to clipping (0=safe, 1=clipping)
    bool headroomAlert = false;      // True if headroom warning triggered
    
    // Burst Metric Collection (logged to file, not GUI)
    bool burstMetricsEnabled = false;
    int burstInterval = 100;         // Log burst every N frames
    int burstCount = 0;              // Number of bursts logged this session
    
    // Rolling 2-second averages for diagnostics
    // Updated every frame with exponential moving average (EMA)
    // Alpha = 1 / (frameRate * 2 seconds) ≈ 0.01 at 46.9fps
    struct RollingAverages {
        float inputPeakL = 0.0f;
        float inputPeakR = 0.0f;
        float outputPeakL = 0.0f;
        float outputPeakR = 0.0f;
        float dominantFreq = 0.0f;
        float fftTimeMs = 0.0f;
        float encodeTimeMs = 0.0f;
        float transportTimeMs = 0.0f;
        float sentHue = 0.0f;
        float sentSat = 0.0f;
        float recvHue = 0.0f;
        float recvSat = 0.0f;
        float snrDb = 0.0f;          // Signal-to-noise ratio (computed)
        float inputOutputDelta = 0.0f; // Difference between input and output
    };
    RollingAverages rolling;
    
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
    void setUsePhaseVocoder(bool use) { m_guiState.usePhaseVocoder = use; }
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
    
    // Scaling support
    void setupWindowCallbacks();
    void updateDPIScale();
    void rebuildFonts();
    void applyScaledStyle();
    static void windowSizeCallback(GLFWwindow* window, int width, int height);
    static void windowContentScaleCallback(GLFWwindow* window, float xscale, float yscale);
    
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
    
    // Scaling state
    float m_baseFontSize = 16.0f;        // Base font size before scaling
    float m_currentFontScale = 1.0f;     // Current effective scale for fonts
    bool m_fontsNeedRebuild = false;
    float m_lastWindowScale = 1.0f;      // Last calculated window-based scale
    
    // Reference window size for scaling calculations
    static constexpr int REFERENCE_WIDTH = 1260;
    static constexpr int REFERENCE_HEIGHT = 740;
    
    // Minimum window size
    static constexpr int MIN_WINDOW_WIDTH = 800;
    static constexpr int MIN_WINDOW_HEIGHT = 600;
    
    // Scale change threshold for font rebuild (prevents constant rebuilds)
    static constexpr float SCALE_THRESHOLD = 0.05f;
    
    // GUI state
    GUIState m_guiState;
};

} // namespace avrt
