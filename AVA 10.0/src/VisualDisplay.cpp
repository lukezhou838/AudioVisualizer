#include "VisualDisplay.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glad/gl.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <iostream>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace avrt {

// Static instance pointer for callbacks
static VisualDisplay* g_displayInstance = nullptr;

// Simple vertex and fragment shaders for textured quad
static const char* vertexShaderSource = R"(
#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aTexCoord;

out vec2 TexCoord;

uniform vec4 transform;  // x, y, w, h

void main() {
    vec2 pos = aPos * transform.zw + transform.xy;
    pos = pos * 2.0 - 1.0;  // Convert to NDC
    gl_Position = vec4(pos, 0.0, 1.0);
    TexCoord = aTexCoord;
}
)";

static const char* fragmentShaderSource = R"(
#version 330 core
in vec2 TexCoord;
out vec4 FragColor;

uniform sampler2D textureSampler;

void main() {
    FragColor = texture(textureSampler, TexCoord);
}
)";

VisualDisplay::VisualDisplay() = default;

VisualDisplay::~VisualDisplay() {
    shutdown();
}

bool VisualDisplay::initialize(int width, int height, const char* title) {
    m_frameWidth = width;
    m_frameHeight = height;
    
    // Store global instance for callbacks
    g_displayInstance = this;
    
    // Initialize GLFW
    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        return false;
    }
    
    // Enable DPI-aware window creation
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    
    // Create window with OpenGL 3.3 Core Profile
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    
    // Fit window to 1280x800 screen - leave space for taskbar
    m_windowWidth = 1260;
    m_windowHeight = 740;
    m_guiState.windowWidth = m_windowWidth;
    m_guiState.windowHeight = m_windowHeight;
    
    m_window = glfwCreateWindow(m_windowWidth, m_windowHeight, title, nullptr, nullptr);
    if (!m_window) {
        std::cerr << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        return false;
    }
    
    // Set minimum window size
    glfwSetWindowSizeLimits(m_window, MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT, GLFW_DONT_CARE, GLFW_DONT_CARE);
    
    // Setup window callbacks
    setupWindowCallbacks();
    
    glfwMakeContextCurrent(m_window);
    glfwSwapInterval(1);  // Enable vsync
    
    // Load OpenGL functions using GLAD2
    int version = gladLoadGL(glfwGetProcAddress);
    if (version == 0) {
        std::cerr << "Failed to initialize GLAD" << std::endl;
        glfwDestroyWindow(m_window);
        glfwTerminate();
        return false;
    }
    
    std::cout << "OpenGL " << GLAD_VERSION_MAJOR(version) << "." << GLAD_VERSION_MINOR(version) << " loaded" << std::endl;
    
    // Create shader program
    if (!createShaderProgram()) {
        std::cerr << "Failed to create shader program" << std::endl;
        glfwDestroyWindow(m_window);
        glfwTerminate();
        return false;
    }
    
    // Create quad VAO/VBO
    createQuadBuffers();
    
    // Create textures
    createTexture(m_sendTextureId, width, height);
    createTexture(m_receiveTextureId, width, height);
    
    // Get initial DPI scale
    updateDPIScale();
    
    // Initialize ImGui
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    
    // Setup Platform/Renderer backends (must be done before font loading)
    ImGui_ImplGlfw_InitForOpenGL(m_window, true);
    ImGui_ImplOpenGL3_Init("#version 330");
    
    // Load fonts and apply scaled style
    rebuildFonts();
    applyScaledStyle();
    
    m_initialized = true;
    std::cout << "Display initialized: " << m_windowWidth << "x" << m_windowHeight 
              << " (DPI Scale: " << m_guiState.dpiScale << ")" << std::endl;
    
    return true;
}

void VisualDisplay::shutdown() {
    // Clear global instance
    g_displayInstance = nullptr;
    
    // Cleanup ImGui
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    
    if (m_sendTextureId) {
        glDeleteTextures(1, &m_sendTextureId);
        m_sendTextureId = 0;
    }
    if (m_receiveTextureId) {
        glDeleteTextures(1, &m_receiveTextureId);
        m_receiveTextureId = 0;
    }
    
    if (m_quadVAO) {
        glDeleteVertexArrays(1, &m_quadVAO);
        m_quadVAO = 0;
    }
    if (m_quadVBO) {
        glDeleteBuffers(1, &m_quadVBO);
        m_quadVBO = 0;
    }
    
    if (m_shaderProgram) {
        glDeleteProgram(m_shaderProgram);
        m_shaderProgram = 0;
    }
    
    if (m_window) {
        glfwDestroyWindow(m_window);
        m_window = nullptr;
    }
    
    glfwTerminate();
    m_initialized = false;
}

bool VisualDisplay::createShaderProgram() {
    // Compile vertex shader
    unsigned int vertexShader = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vertexShader, 1, &vertexShaderSource, nullptr);
    glCompileShader(vertexShader);
    
    int success;
    char infoLog[512];
    glGetShaderiv(vertexShader, GL_COMPILE_STATUS, &success);
    if (!success) {
        glGetShaderInfoLog(vertexShader, 512, nullptr, infoLog);
        std::cerr << "Vertex shader compilation failed: " << infoLog << std::endl;
        return false;
    }
    
    // Compile fragment shader
    unsigned int fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragmentShader, 1, &fragmentShaderSource, nullptr);
    glCompileShader(fragmentShader);
    
    glGetShaderiv(fragmentShader, GL_COMPILE_STATUS, &success);
    if (!success) {
        glGetShaderInfoLog(fragmentShader, 512, nullptr, infoLog);
        std::cerr << "Fragment shader compilation failed: " << infoLog << std::endl;
        glDeleteShader(vertexShader);
        return false;
    }
    
    // Link shader program
    m_shaderProgram = glCreateProgram();
    glAttachShader(m_shaderProgram, vertexShader);
    glAttachShader(m_shaderProgram, fragmentShader);
    glLinkProgram(m_shaderProgram);
    
    glGetProgramiv(m_shaderProgram, GL_LINK_STATUS, &success);
    if (!success) {
        glGetProgramInfoLog(m_shaderProgram, 512, nullptr, infoLog);
        std::cerr << "Shader program linking failed: " << infoLog << std::endl;
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        return false;
    }
    
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    
    // Get uniform locations
    m_transformLoc = glGetUniformLocation(m_shaderProgram, "transform");
    
    return true;
}

void VisualDisplay::createQuadBuffers() {
    // Quad vertices: position (x, y) and texture coords (u, v)
    float vertices[] = {
        // pos      // tex
        0.0f, 0.0f, 0.0f, 1.0f,  // bottom-left
        1.0f, 0.0f, 1.0f, 1.0f,  // bottom-right
        1.0f, 1.0f, 1.0f, 0.0f,  // top-right
        
        0.0f, 0.0f, 0.0f, 1.0f,  // bottom-left
        1.0f, 1.0f, 1.0f, 0.0f,  // top-right
        0.0f, 1.0f, 0.0f, 0.0f   // top-left
    };
    
    glGenVertexArrays(1, &m_quadVAO);
    glGenBuffers(1, &m_quadVBO);
    
    glBindVertexArray(m_quadVAO);
    
    glBindBuffer(GL_ARRAY_BUFFER, m_quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    
    // Position attribute
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    
    // Texture coord attribute
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);
    
    glBindVertexArray(0);
}

// ============================================================================
// SCALING SUPPORT FUNCTIONS
// ============================================================================

void VisualDisplay::setupWindowCallbacks() {
    // Store this pointer in window user data for callbacks
    glfwSetWindowUserPointer(m_window, this);
    
    // Set window size callback
    glfwSetWindowSizeCallback(m_window, windowSizeCallback);
    
    // Set content scale callback for DPI changes (e.g., moving between monitors)
    glfwSetWindowContentScaleCallback(m_window, windowContentScaleCallback);
}

void VisualDisplay::windowSizeCallback(GLFWwindow* window, int width, int height) {
    VisualDisplay* display = static_cast<VisualDisplay*>(glfwGetWindowUserPointer(window));
    if (display && width > 0 && height > 0) {
        display->m_windowWidth = width;
        display->m_windowHeight = height;
        display->m_guiState.windowWidth = width;
        display->m_guiState.windowHeight = height;
        
        // Calculate window-based scale if auto-scaling is enabled
        if (display->m_guiState.autoScaleWithWindow) {
            // Scale based on geometric mean of width and height ratios
            float widthRatio = static_cast<float>(width) / static_cast<float>(REFERENCE_WIDTH);
            float heightRatio = static_cast<float>(height) / static_cast<float>(REFERENCE_HEIGHT);
            float newWindowScale = std::sqrt(widthRatio * heightRatio);
            
            // Clamp to reasonable range
            newWindowScale = std::clamp(newWindowScale, 0.5f, 2.5f);
            
            // Check if scale changed significantly
            if (std::abs(newWindowScale - display->m_lastWindowScale) > SCALE_THRESHOLD) {
                display->m_guiState.windowScale = newWindowScale;
                display->m_lastWindowScale = newWindowScale;
                display->m_guiState.effectiveScale = display->m_guiState.uiScale * 
                                                      display->m_guiState.dpiScale * 
                                                      newWindowScale;
                display->m_fontsNeedRebuild = true;
            }
        }
    }
}

void VisualDisplay::windowContentScaleCallback(GLFWwindow* window, float xscale, float yscale) {
    VisualDisplay* display = static_cast<VisualDisplay*>(glfwGetWindowUserPointer(window));
    if (display) {
        float newScale = std::max(xscale, yscale);
        if (std::abs(newScale - display->m_guiState.dpiScale) > 0.01f) {
            display->m_guiState.dpiScale = newScale;
            // Recalculate with window scale
            if (display->m_guiState.autoScaleWithWindow) {
                display->m_guiState.effectiveScale = display->m_guiState.uiScale * 
                                                     newScale * 
                                                     display->m_guiState.windowScale;
            } else {
                display->m_guiState.effectiveScale = display->m_guiState.uiScale * newScale;
            }
            display->m_fontsNeedRebuild = true;
        }
    }
}

void VisualDisplay::updateDPIScale() {
    float xscale = 1.0f, yscale = 1.0f;
    glfwGetWindowContentScale(m_window, &xscale, &yscale);
    m_guiState.dpiScale = std::max(xscale, yscale);
    
    // Calculate initial window scale
    float widthRatio = static_cast<float>(m_windowWidth) / static_cast<float>(REFERENCE_WIDTH);
    float heightRatio = static_cast<float>(m_windowHeight) / static_cast<float>(REFERENCE_HEIGHT);
    m_guiState.windowScale = std::clamp(std::sqrt(widthRatio * heightRatio), 0.5f, 2.5f);
    m_lastWindowScale = m_guiState.windowScale;
    
    // Calculate effective scale including window scale when auto-scaling is enabled
    if (m_guiState.autoScaleWithWindow) {
        m_guiState.effectiveScale = m_guiState.uiScale * m_guiState.dpiScale * m_guiState.windowScale;
    } else {
        m_guiState.effectiveScale = m_guiState.uiScale * m_guiState.dpiScale;
    }
    m_currentFontScale = m_guiState.effectiveScale;
}

void VisualDisplay::rebuildFonts() {
    ImGuiIO& io = ImGui::GetIO();
    
    // Calculate font size based on effective scale
    float fontSize = m_baseFontSize * m_guiState.effectiveScale;
    
    // Clamp font size to reasonable range
    fontSize = std::clamp(fontSize, 10.0f, 48.0f);
    
    // Clear existing fonts
    io.Fonts->Clear();
    
    // Load font at scaled size
    ImFontConfig fontConfig;
    fontConfig.SizePixels = fontSize;
    fontConfig.OversampleH = 2;
    fontConfig.OversampleV = 2;
    io.Fonts->AddFontDefault(&fontConfig);
    
    // Also add a smaller font for labels (75% of main font)
    ImFontConfig smallFontConfig;
    smallFontConfig.SizePixels = fontSize * 0.75f;
    smallFontConfig.OversampleH = 2;
    smallFontConfig.OversampleV = 2;
    io.Fonts->AddFontDefault(&smallFontConfig);
    
    // Build font atlas
    io.Fonts->Build();
    
    // Invalidate renderer font texture
    if (m_initialized) {
        ImGui_ImplOpenGL3_DestroyFontsTexture();
        ImGui_ImplOpenGL3_CreateFontsTexture();
    }
    
    m_currentFontScale = m_guiState.effectiveScale;
    m_fontsNeedRebuild = false;
    
    std::cout << "Fonts rebuilt at scale: " << m_guiState.effectiveScale 
              << " (font size: " << fontSize << "px)" << std::endl;
}

void VisualDisplay::applyScaledStyle() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    
    float scale = m_guiState.effectiveScale;
    
    // Scale all sizes proportionally
    style.WindowRounding = 6.0f * scale;
    style.FrameRounding = 4.0f * scale;
    style.GrabRounding = 4.0f * scale;
    style.ScrollbarSize = 16.0f * scale;
    style.ScrollbarRounding = 4.0f * scale;
    style.GrabMinSize = 14.0f * scale;
    style.FramePadding = ImVec2(6.0f * scale, 4.0f * scale);
    style.ItemSpacing = ImVec2(8.0f * scale, 6.0f * scale);
    style.ItemInnerSpacing = ImVec2(6.0f * scale, 4.0f * scale);
    style.WindowPadding = ImVec2(10.0f * scale, 10.0f * scale);
    style.IndentSpacing = 20.0f * scale;
    style.ColumnsMinSpacing = 6.0f * scale;
    style.TabRounding = 4.0f * scale;
    
    // Colors - keep same as original
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.1f, 0.1f, 0.12f, 0.98f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.2f, 0.2f, 0.25f, 1.0f);
    style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.4f, 0.6f, 0.9f, 1.0f);
    style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.5f, 0.7f, 1.0f, 1.0f);
    
    // Scale-dependent display properties
    style.ScaleAllSizes(1.0f);  // Already scaled manually, prevent double-scaling
}

void VisualDisplay::createTexture(unsigned int& textureId, int width, int height) {
    glGenTextures(1, &textureId);
    glBindTexture(GL_TEXTURE_2D, textureId);
    
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    
    // Allocate texture (RGBA float)
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    
    glBindTexture(GL_TEXTURE_2D, 0);
}

void VisualDisplay::updateTexture(unsigned int textureId, const VisualFrame& frame) {
    if (textureId == 0 || frame.pixels.empty()) return;
    
    glBindTexture(GL_TEXTURE_2D, textureId);
    
    // Check if texture needs to be resized
    GLint currentWidth = 0, currentHeight = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &currentWidth);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &currentHeight);
    
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        std::cerr << "OpenGL error before texture update: " << err << std::endl;
    }
    
    if (currentWidth != frame.width || currentHeight != frame.height) {
        // Resize texture
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, frame.width, frame.height, 0, GL_RGBA, GL_FLOAT, frame.pixels.data());
        
        err = glGetError();
        if (err != GL_NO_ERROR) {
            std::cerr << "OpenGL error during texture resize: " << err << std::endl;
        }
    } else {
        // Update existing texture
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, frame.width, frame.height,
                        GL_RGBA, GL_FLOAT, frame.pixels.data());
        
        err = glGetError();
        if (err != GL_NO_ERROR) {
            std::cerr << "OpenGL error during texture update: " << err << std::endl;
        }
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

void VisualDisplay::updateSendFrame(const VisualFrame& frame) {
    if (!m_initialized) return;
    // Always update texture so it's ready when preview is enabled
    updateTexture(m_sendTextureId, frame);
}

void VisualDisplay::updateReceiveFrame(const VisualFrame& frame) {
    if (!m_initialized || !m_showReceive) return;
    updateTexture(m_receiveTextureId, frame);
}

void VisualDisplay::updateInputLevels(float leftLevel, float rightLevel) {
    m_guiState.inputLevelL = leftLevel;
    m_guiState.inputLevelR = rightLevel;
}

void VisualDisplay::updateStatus(float cpuLoad, float fftTimeMs, uint64_t framesSent, uint64_t framesReceived) {
    m_guiState.cpuLoad = cpuLoad;
    m_guiState.fftTimeMs = fftTimeMs;
    m_guiState.framesSent = framesSent;
    m_guiState.framesReceived = framesReceived;
}

void VisualDisplay::renderGUI() {
    // Check if fonts or scale need to be rebuilt
    if (m_fontsNeedRebuild || m_guiState.scaleChanged) {
        // Recalculate effective scale with all factors
        if (m_guiState.autoScaleWithWindow) {
            m_guiState.effectiveScale = m_guiState.uiScale * m_guiState.dpiScale * m_guiState.windowScale;
        } else {
            m_guiState.effectiveScale = m_guiState.uiScale * m_guiState.dpiScale;
        }
        rebuildFonts();
        applyScaledStyle();
        m_guiState.scaleChanged = false;
        m_fontsNeedRebuild = false;
    }
    
    // Start ImGui frame
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    
    // Calculate scale factor for UI elements
    float scale = m_guiState.effectiveScale;
    
    // Options for dropdowns
    static const char* fftSizeLabels[] = { "256", "512", "1024", "2048", "4096", "8192" };
    static const char* hopSizeLabels[] = { "256", "512", "1024", "2048", "4096" };
    static const char* imageSizeLabels[] = { "64", "128", "256", "512", "1024" };
    static const char* windowLabels[] = { "Hanning", "Hamming", "Blackman", "FlatTop" };
    static const char* bprLabels[] = { "1", "2", "4", "8", "16", "32", "64", "128" };
    
    // Calculate proportional sizes based on window dimensions
    float windowWidth = static_cast<float>(m_windowWidth);
    float windowHeight = static_cast<float>(m_windowHeight);
    
    // Margin scales with effective scale
    float margin = 10.0f * scale;
    
    // Control panel: use proportion of window width, constrained to usable range
    // Base size at reference resolution, scaled proportionally
    float baseControlWidth = 380.0f;
    float minControlWidth = 280.0f;
    float maxControlWidthRatio = 0.4f;  // Max 40% of window width
    
    // Calculate control panel width: scale with effective scale but constrain to window
    float controlPanelWidth = baseControlWidth * scale;
    controlPanelWidth = std::clamp(controlPanelWidth, 
                                    minControlWidth * std::min(scale, 1.0f),
                                    windowWidth * maxControlWidthRatio);
    
    // Control panel height fills available vertical space
    float controlPanelHeight = windowHeight - margin * 2;
    
    // Main control panel - positioned at left
    ImGui::SetNextWindowPos(ImVec2(margin, margin), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(controlPanelWidth, controlPanelHeight), ImGuiCond_FirstUseEver);
    // No max constraints - allow user to resize freely
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(minControlWidth, 350.0f),  // Minimum size (absolute)
        ImVec2(10000.0f, 10000.0f)  // Effectively no maximum
    );
    
    ImGui::Begin("AudioVisualizerRT-Review", nullptr, ImGuiWindowFlags_NoCollapse);
    
    // Calculate and update frame rate
    m_guiState.frameRate = m_guiState.calculateFrameRate();
    
    // Status section
    ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "STATUS");
    ImGui::Text("Frame Rate: %.1f fps", m_guiState.frameRate);
    ImGui::Text("FFT: %.2fms | CPU: %.1f%%", m_guiState.fftTimeMs, m_guiState.cpuLoad * 100.0f);
    ImGui::Text("Sent: %llu | Recv: %llu", m_guiState.framesSent, m_guiState.framesReceived);
    
    // Connection status
    ImGui::TextColored(m_guiState.spoutSenderActive ? ImVec4(0.2f, 1.0f, 0.2f, 1.0f) : ImVec4(1.0f, 0.3f, 0.3f, 1.0f),
                       m_guiState.spoutSenderActive ? "Spout Send: ACTIVE" : "Spout Send: -");
    ImGui::SameLine();
    ImGui::TextColored(m_guiState.spoutReceiverActive ? ImVec4(0.2f, 1.0f, 0.2f, 1.0f) : ImVec4(0.8f, 0.8f, 0.3f, 1.0f),
                       m_guiState.spoutReceiverActive ? "Recv: ACTIVE" : "Recv: Wait");
    
    // Input level meters - scale the progress bar height
    float meterHeight = 16.0f * scale;
    ImGui::Text("Input Levels:");
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.2f, 0.8f, 0.2f, 1.0f));
    ImGui::ProgressBar(m_guiState.inputLevelL, ImVec2(-1, meterHeight), "L");
    ImGui::ProgressBar(m_guiState.inputLevelR, ImVec2(-1, meterHeight), "R");
    ImGui::PopStyleColor();
    
    // Input dB display
    float inputDbL = (m_guiState.inputLevelL > 0.0001f) ? 20.0f * std::log10(m_guiState.inputLevelL) : -80.0f;
    float inputDbR = (m_guiState.inputLevelR > 0.0001f) ? 20.0f * std::log10(m_guiState.inputLevelR) : -80.0f;
    ImGui::Text("L: %.3f (%.1f dB)  R: %.3f (%.1f dB)", 
                m_guiState.inputLevelL, inputDbL, m_guiState.inputLevelR, inputDbR);
    
    // Input clipping indicator
    if (m_guiState.inputClipped) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), " CLIP!");
    }
    
    // Output level meters
    ImGui::Text("Output Levels:");
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.2f, 0.6f, 1.0f, 1.0f));
    ImGui::ProgressBar(m_guiState.outputLevelL, ImVec2(-1, meterHeight), "L");
    ImGui::ProgressBar(m_guiState.outputLevelR, ImVec2(-1, meterHeight), "R");
    ImGui::PopStyleColor();
    
    // Output dB display
    float outputDbL = (m_guiState.outputLevelL > 0.0001f) ? 20.0f * std::log10(m_guiState.outputLevelL) : -80.0f;
    float outputDbR = (m_guiState.outputLevelR > 0.0001f) ? 20.0f * std::log10(m_guiState.outputLevelR) : -80.0f;
    ImGui::Text("L: %.3f (%.1f dB)  R: %.3f (%.1f dB)", 
                m_guiState.outputLevelL, outputDbL, m_guiState.outputLevelR, outputDbR);
    
    // Output clipping indicator
    if (m_guiState.outputClipped) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), " CLIP!");
    }
    
    ImGui::Separator();
    
    // Frequency/Hue Monitoring
    ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "FREQUENCY");
    ImGui::Text("Input:  %.1f Hz (Hue: %.3f)", m_guiState.inputDominantFreq, m_guiState.inputDominantHue);
    ImGui::Text("Output: %.1f Hz (Hue: %.3f)", m_guiState.outputDominantFreq, m_guiState.outputDominantHue);
    
    // Spout HSV Monitoring
    ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "SPOUT HSV");
    ImGui::Text("Sent:     H=%.3f S=%.3f", m_guiState.sentDominantHue, m_guiState.sentDominantSaturation);
    ImGui::Text("Received: H=%.3f S=%.3f", m_guiState.receivedDominantHue, m_guiState.receivedDominantSaturation);
    
    // Diagnostic Checkpoints (collapsible)
    if (ImGui::CollapsingHeader("Diagnostic Checkpoints")) {
        ImGui::Text("Peak Before FFT: %.6f", m_guiState.diagInputPeakBeforeFFT);
        ImGui::Text("Raw FFT Mag Max: %.6f", m_guiState.diagRawMagnitudeMax);
        ImGui::Text("Normalized Mag Max: %.6f", m_guiState.diagNormalizedMagnitudeMax);
        ImGui::Text("Max Saturation: %.6f", m_guiState.diagMaxSaturation);
    }
    
    ImGui::Separator();
    
    // Use tabs for organization
    if (ImGui::BeginTabBar("MainTabs")) {
        
        // Processing Tab
        if (ImGui::BeginTabItem("Processing")) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "FFT Settings");
            
            int prevFFT = m_guiState.fftSizeIndex;
            int prevHop = m_guiState.hopSizeIndex;
            int prevImg = m_guiState.imageSizeIndex;
            int prevWin = m_guiState.windowFunction;
            
            ImGui::Combo("FFT Size", &m_guiState.fftSizeIndex, fftSizeLabels, IM_ARRAYSIZE(fftSizeLabels));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("FFT Size (Frequency Resolution)\n"
                                  "-----------------------------------\n"
                                  "Number of audio samples per FFT analysis window.\n\n"
                                  "HIGHER (4096-8192):\n"
                                  "+ Better frequency resolution (distinguish close notes)\n"
                                  "+ More spectral detail and accuracy\n"
                                  "- Higher latency (larger buffer needed)\n"
                                  "- Lower temporal resolution (slower transient response)\n"
                                  "- More CPU/memory usage\n\n"
                                  "LOWER (256-512):\n"
                                  "+ Lower latency, faster response\n"
                                  "+ Better for percussive/transient material\n"
                                  "- Frequency bins are wider (less precise)\n\n"
                                  "Recommended: 2048 for music, 1024 for low-latency.");
            }
            ImGui::Combo("Hop Size", &m_guiState.hopSizeIndex, hopSizeLabels, IM_ARRAYSIZE(hopSizeLabels));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Hop Size (Time Resolution)\n"
                                  "--------------------------\n"
                                  "Samples between consecutive FFT frames.\n\n"
                                  "SMALLER (256-512):\n"
                                  "+ Higher frame rate (smoother visual output)\n"
                                  "+ Better temporal resolution\n"
                                  "- Higher CPU usage (more FFTs per second)\n"
                                  "- More data to transmit via Spout\n\n"
                                  "LARGER (2048-4096):\n"
                                  "+ Lower CPU usage\n"
                                  "+ Lower frame rate\n"
                                  "- Choppier visual updates\n\n"
                                  "Overlap = 1 - (HopSize/FFTSize)\n"
                                  "75%% overlap (Hop=FFT/4) is ideal for quality.\n"
                                  "Frame rate = SampleRate / HopSize.");
            }
            ImGui::Combo("Image Size", &m_guiState.imageSizeIndex, imageSizeLabels, IM_ARRAYSIZE(imageSizeLabels));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Image Size (Output Resolution)\n"
                                  "-------------------------------\n"
                                  "Resolution of the Spout texture (NxN pixels).\n\n"
                                  "LARGER (512-1024):\n"
                                  "+ More bins can be encoded without loss\n"
                                  "+ Higher fidelity for large FFT sizes\n"
                                  "- More GPU memory and bandwidth\n"
                                  "- Slower Spout transfer\n\n"
                                  "SMALLER (64-128):\n"
                                  "+ Faster Spout transfer\n"
                                  "+ Lower memory usage\n"
                                  "- May not fit all FFT bins without data loss\n\n"
                                  "Match to FFT size / bins per row for lossless.\n"
                                  "256x256 fits 2048 bins at 8 bins/row.");
            }
            ImGui::Combo("Window", &m_guiState.windowFunction, windowLabels, IM_ARRAYSIZE(windowLabels));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Window Function\n"
                                  "----------------\n"
                                  "Shapes the FFT analysis window to reduce spectral leakage.\n\n"
                                  "HANNING: Good all-around choice. Moderate side lobes.\n"
                                  "Best for general music analysis.\n\n"
                                  "HAMMING: Similar to Hanning with slightly different\n"
                                  "sidelobe characteristics. Good for speech.\n\n"
                                  "BLACKMAN: Excellent sidelobe suppression (-58dB).\n"
                                  "Best frequency isolation but wider main lobe.\n\n"
                                  "FLAT-TOP: Best amplitude accuracy (minimal scalloping).\n"
                                  "Wide main lobe - poor frequency resolution.\n"
                                  "Use for precise amplitude measurements.\n\n"
                                  "For visualization: Hanning or Blackman recommended.");
            }
            
            ImGui::Text("FFT=%d, Hop=%d, Image=%dx%d", 
                        m_guiState.getFFTSize(), m_guiState.getHopSize(),
                        m_guiState.getImageSize(), m_guiState.getImageSize());
            ImGui::Text("Frame Rate: %.2f fps", m_guiState.calculateFrameRate());
            
            if (prevFFT != m_guiState.fftSizeIndex || prevHop != m_guiState.hopSizeIndex || 
                prevImg != m_guiState.imageSizeIndex || prevWin != m_guiState.windowFunction) {
                m_guiState.settingsNeedRestart = true;
            }
            
            if (m_guiState.settingsNeedRestart) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.4f, 0.1f, 1.0f));
                if (ImGui::Button("Apply & Restart", ImVec2(-1, 30.0f * scale))) {
                    m_guiState.parametersChanged = true;
                    m_guiState.settingsNeedRestart = false;
                }
                ImGui::PopStyleColor();
            }
            
            ImGui::EndTabItem();
        }
        
        // Encoding Tab
        if (ImGui::BeginTabItem("Encoding")) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Visual Encoding");
            
            ImGui::Combo("Bins/Row", &m_guiState.binsPerRowIndex, bprLabels, IM_ARRAYSIZE(bprLabels));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Bins Per Row (Spatial Encoding)\n"
                                  "-------------------------------\n"
                                  "How many frequency bins are packed into each pixel row.\n\n"
                                  "FEWER (1-4 bins/row):\n"
                                  "+ Each bin gets more horizontal pixels\n"
                                  "+ Easier to see individual frequencies\n"
                                  "- Requires taller image to fit all bins\n\n"
                                  "MORE (32-128 bins/row):\n"
                                  "+ Compact encoding, more bins fit in image\n"
                                  "+ Better for small image sizes\n"
                                  "- Each bin has fewer pixels (less visible)\n\n"
                                  "Total rows needed = FFT bins / bins per row.\n"
                                  "Ensure image height >= total rows for lossless.");
            }
            ImGui::SliderFloat("Min Freq", &m_guiState.frequencyMin, 10.0f, 1000.0f, "%.0f Hz");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Minimum Frequency (Low Cut)\n"
                                  "---------------------------\n"
                                  "Lowest frequency to include in visualization.\n\n"
                                  "HIGHER (100-500Hz):\n"
                                  "+ Filters out sub-bass rumble and DC offset\n"
                                  "+ More visual range for mid/high frequencies\n"
                                  "- Loses low bass information\n\n"
                                  "LOWER (20-50Hz):\n"
                                  "+ Captures full bass content\n"
                                  "+ Better for bass-heavy music\n\n"
                                  "20Hz = human hearing limit\n"
                                  "50Hz = typical subwoofer cutoff\n"
                                  "100Hz = removes most rumble");
            }
            ImGui::SliderFloat("Max Freq", &m_guiState.frequencyMax, 1000.0f, 22000.0f, "%.0f Hz");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Maximum Frequency (High Cut)\n"
                                  "----------------------------\n"
                                  "Highest frequency to include in visualization.\n\n"
                                  "HIGHER (16000-22000Hz):\n"
                                  "+ Captures full audio spectrum\n"
                                  "+ Shows high frequency detail (cymbals, air)\n"
                                  "- Upper bins often have little energy\n\n"
                                  "LOWER (8000-12000Hz):\n"
                                  "+ Focuses on perceptually important range\n"
                                  "+ More resolution in mid frequencies\n\n"
                                  "20000Hz = human hearing limit\n"
                                  "16000Hz = most musical content\n"
                                  "Nyquist = SampleRate / 2 (max possible)");
            }
            ImGui::SliderFloat("dB Floor", &m_guiState.minDb, -120.0f, -20.0f, "%.0f dB");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Dynamic range floor for amplitude encoding.\n"
                                  "Lower values = more dynamic range but less precision per dB.\n"
                                  "-80dB: Good for most music (80dB range)\n"
                                  "-120dB: Matches 24-bit WAV fidelity\n"
                                  "-144dB: Maximum (overkill for most audio)");
            }
            
            ImGui::Checkbox("Log Frequency", &m_guiState.useLogFrequency);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Log Frequency Mapping (Hue Encoding)\n"
                                  "----------------------------------------\n"
                                  "Maps frequency to hue on a logarithmic scale.\n\n"
                                  "ON (Recommended): Musical intervals appear as equal\n"
                                  "color steps. 20Hz-40Hz and 10kHz-20kHz span same hue\n"
                                  "range. Matches human pitch perception.\n\n"
                                  "OFF: Linear frequency to hue. High frequencies dominate\n"
                                  "visually. 40Hz-80Hz appears tiny vs 10kHz-20kHz.\n\n"
                                  "This is LOSSLESS - no information is lost.\n"
                                  "Does not affect audio reconstruction quality.");
            }
            
            ImGui::Checkbox("Log Y Layout (Encode Only)", &m_guiState.useLogYMapping);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Log Y Layout (Encode Visual Layout Only)\n"
                                  "-----------------------------------------\n"
                                  "Controls how the ENCODER arranges pixels vertically.\n"
                                  "Does NOT affect decode - decode ALWAYS uses hue for frequency.\n\n"
                                  "ON: Bass frequencies get more vertical space.\n"
                                  "Better for visualization and visual processing.\n"
                                  "WARNING: Multiple bins may map to same pixel row.\n\n"
                                  "OFF (Default): Each FFT bin gets unique Y position.\n"
                                  "Produces a more compact, structured visual layout.\n\n"
                                  "NOTE: Audio quality is NOT affected by this setting\n"
                                  "because the decoder always reads frequency from hue.");
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Decode Options");
            
            ImGui::Checkbox("Pixel-Count Weighting", &m_guiState.usePixelCountWeighting);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Pixel-Count Amplitude Weighting\n"
                                  "--------------------------------\n"
                                  "When enabled, frequencies that cover more pixels\n"
                                  "in the image are proportionally louder.\n\n"
                                  "This creates a perceptual link between visual area\n"
                                  "and audio volume: more visual presence = louder sound.\n\n"
                                  "Example: 1000 green pixels vs 1 red pixel.\n"
                                  "Without weighting: both frequencies play at max saturation.\n"
                                  "With weighting: green is much louder than red.\n\n"
                                  "Only affects TD-received visuals, not internal round-trip.");
            }
            
            if (m_guiState.usePixelCountWeighting) {
                ImGui::SliderFloat("Weight Exponent", &m_guiState.pixelCountExponent, 0.0f, 1.0f, "%.2f");
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Pixel-Count Weight Exponent\n"
                                      "---------------------------\n"
                                      "Controls how strongly pixel count affects volume.\n\n"
                                      "0.0 = No effect (same as weighting off)\n"
                                      "0.3 = Gentle (Stevens' power law)\n"
                                      "0.5 = Square root (recommended, ~30dB range)\n"
                                      "1.0 = Linear (most aggressive, can be extreme)");
                }
            }
            
            ImGui::Checkbox("External Source Mode", &m_guiState.isExternalSource);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("External Source Mode (TD Visuals)\n"
                                  "----------------------------------\n"
                                  "Enable when receiving visuals from TouchDesigner\n"
                                  "or any external source that did NOT go through\n"
                                  "AVA's audio encoder.\n\n"
                                  "ON: Removes the x2 magnitude multiplier that exists\n"
                                  "for internal audio round-trip compensation.\n"
                                  "Prevents saturation=1.0 from producing amplitude=2.0.\n\n"
                                  "OFF: Internal round-trip mode. The x2 compensates for\n"
                                  "the encoder averaging L+R channels (dividing by 2).");
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Smoothing");
            ImGui::SliderFloat("Attack", &m_guiState.attackSmoothing, 0.0f, 1.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Attack Smoothing (Rise Time)\n"
                                  "----------------------------\n"
                                  "How quickly values can increase between frames.\n\n"
                                  "HIGHER (0.8-1.0):\n"
                                  "+ Smoother, more gradual rise\n"
                                  "+ Reduces visual jitter\n"
                                  "- Slower response to transients\n"
                                  "- Attack of drums/percussion is softened\n\n"
                                  "LOWER (0.0-0.3):\n"
                                  "+ Instant response to level increases\n"
                                  "+ Sharp, punchy transients visible\n"
                                  "- Can appear jittery\n\n"
                                  "0.0 = No smoothing (raw FFT values)\n"
                                  "0.5 = Balanced response\n"
                                  "1.0 = Maximum smoothing");
            }
            ImGui::SliderFloat("Release", &m_guiState.releaseSmoothing, 0.0f, 1.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Release Smoothing (Fall Time)\n"
                                  "-----------------------------\n"
                                  "How quickly values can decrease between frames.\n\n"
                                  "HIGHER (0.8-1.0):\n"
                                  "+ Longer visual 'tails' after sounds\n"
                                  "+ Smoother decay, more fluid motion\n"
                                  "- Past audio persists in visual\n\n"
                                  "LOWER (0.0-0.3):\n"
                                  "+ Quick decay after sound stops\n"
                                  "+ More responsive to silence\n"
                                  "- Can appear flickery\n\n"
                                  "0.0 = Instant decay (raw FFT values)\n"
                                  "0.7 = Good for flowing visualization\n"
                                  "0.95 = Long glowing trails");
            }
            
            ImGui::EndTabItem();
        }
        
        // Audio Tab
        if (ImGui::BeginTabItem("Audio")) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Audio Input (Capture Device)");
            
            ImGui::Text("Input Device:");
            {
                std::string inputPreview = "Default";
                if (m_guiState.selectedInputDevice >= 0 && 
                    m_guiState.selectedInputDevice < static_cast<int>(m_guiState.inputDevices.size())) {
                    inputPreview = m_guiState.inputDevices[m_guiState.selectedInputDevice].name;
                }
                
                if (ImGui::BeginCombo("##Input", inputPreview.c_str())) {
                    bool sel = (m_guiState.selectedInputDevice == -1);
                    if (ImGui::Selectable("Default", sel)) {
                        m_guiState.selectedInputDevice = -1;
                        m_guiState.audioDeviceChanged = true;
                    }
                    
                    for (int i = 0; i < static_cast<int>(m_guiState.inputDevices.size()); i++) {
                        sel = (m_guiState.selectedInputDevice == i);
                        if (ImGui::Selectable(m_guiState.inputDevices[i].name.c_str(), sel)) {
                            m_guiState.selectedInputDevice = i;
                            m_guiState.audioDeviceChanged = true;
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            
            // Show available input devices count
            ImGui::Text("(%d capture devices available)", static_cast<int>(m_guiState.inputDevices.size()));
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Audio Output (Playback Device)");
            
            ImGui::Text("Output Device:");
            {
                std::string outputPreview = "Default";
                if (m_guiState.selectedOutputDevice >= 0 && 
                    m_guiState.selectedOutputDevice < static_cast<int>(m_guiState.outputDevices.size())) {
                    outputPreview = m_guiState.outputDevices[m_guiState.selectedOutputDevice].name;
                }
                
                if (ImGui::BeginCombo("##Output", outputPreview.c_str())) {
                    bool sel = (m_guiState.selectedOutputDevice == -1);
                    if (ImGui::Selectable("Default", sel)) {
                        m_guiState.selectedOutputDevice = -1;
                        m_guiState.audioDeviceChanged = true;
                    }
                    
                    for (int i = 0; i < static_cast<int>(m_guiState.outputDevices.size()); i++) {
                        sel = (m_guiState.selectedOutputDevice == i);
                        if (ImGui::Selectable(m_guiState.outputDevices[i].name.c_str(), sel)) {
                            m_guiState.selectedOutputDevice = i;
                            m_guiState.audioDeviceChanged = true;
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            
            ImGui::Separator();
            ImGui::SliderFloat("In Gain", &m_guiState.inputGain, 0.0f, 4.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Input Gain (Pre-FFT)\n"
                                  "--------------------\n"
                                  "Amplification applied before FFT analysis.\n\n"
                                  "HIGHER (>1.0):\n"
                                  "+ Boost weak signals for better visibility\n"
                                  "- Can cause clipping/saturation\n"
                                  "- Distorts amplitude accuracy\n\n"
                                  "LOWER (<1.0):\n"
                                  "+ Attenuate hot signals to prevent clipping\n"
                                  "+ Useful for very loud sources\n\n"
                                  "1.0 = Unity gain (no change)\n"
                                  "2.0 = +6dB boost\n"
                                  "4.0 = +12dB boost (max)\n\n"
                                  "Affects FFT analysis, not output audio.");
            }
            ImGui::SliderFloat("Out Gain", &m_guiState.outputGain, 0.0f, 4.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Output Gain (Post-Processing)\n"
                                  "-----------------------------\n"
                                  "Amplification applied to decoded audio output.\n\n"
                                  "HIGHER (>1.0):\n"
                                  "+ Boost reconstructed audio level\n"
                                  "- Can cause clipping if too high\n\n"
                                  "LOWER (<1.0):\n"
                                  "+ Attenuate output to prevent clipping\n"
                                  "+ Useful for level matching\n\n"
                                  "1.0 = Unity gain (no change)\n"
                                  "2.0 = +6dB boost\n"
                                  "0.5 = -6dB cut\n\n"
                                  "Adjust to match input loudness.");
            }
            ImGui::Checkbox("Bypass", &m_guiState.bypassProcessing);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Bypass Processing\n"
                                  "------------------\n"
                                  "Skip FFT processing and pass audio through directly.\n\n"
                                  "ON: Audio passes unchanged from input to output.\n"
                                  "    Useful for testing audio routing.\n"
                                  "    Visual output still works.\n\n"
                                  "OFF: Normal operation with FFT encoding/decoding.");
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f), "Output Limiter");
            
            const char* limiterModes[] = { "None (Raw)", "Soft Clip", "Tape Saturation", "Analog Warmth", "Lookahead Limiter" };
            if (ImGui::Combo("Limiter Mode", &m_guiState.limiterMode, limiterModes, 5)) {
                m_guiState.limiterChanged = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Output Limiter Mode\n"
                                  "-------------------\n"
                                  "Controls how audio peaks exceeding the threshold are handled:\n\n"
                                  "None: No limiting. Raw output may clip (harsh digital distortion).\n\n"
                                  "Soft Clip: tanh curve compresses peaks smoothly.\n"
                                  "  Transparent for signals below threshold.\n"
                                  "  Generates odd harmonics (3rd, 5th).\n\n"
                                  "Tape Saturation: Starts compressing earlier with\n"
                                  "  a gentler curve. Mimics analog tape behavior.\n"
                                  "  Musical compression, gradual saturation.\n\n"
                                  "Analog Warmth: Asymmetric saturation that adds\n"
                                  "  even harmonics (2nd, 4th) like tube amplifiers.\n"
                                  "  Adds 'warmth' to the signal, subtle coloring.\n\n"
                                  "Lookahead Limiter: Scans ahead ~1ms to anticipate\n"
                                  "  peaks and applies smooth gain reduction.\n"
                                  "  Cleanest limiting, preserves transients.");
            }
            
            if (m_guiState.limiterMode > 0) {
                if (ImGui::SliderFloat("Limiter Threshold", &m_guiState.limiterThreshold, 0.1f, 1.0f, "%.2f")) {
                    m_guiState.limiterChanged = true;
                }
                if (ImGui::IsItemHovered()) {
                    float threshDb = 20.0f * std::log10(std::max(0.001f, m_guiState.limiterThreshold));
                    ImGui::SetTooltip("Limiter Threshold (%.1f dB)\n"
                                      "-------------------------\n"
                                      "Level at which limiting/saturation begins.\n\n"
                                      "0.8 = -1.9 dB (default, conservative)\n"
                                      "0.5 = -6.0 dB (heavier saturation)\n"
                                      "1.0 = 0.0 dB (limiter only at true clipping)\n\n"
                                      "Lower values = more processing, more coloring.\n"
                                      "Higher values = more transparent.", threshDb);
                }
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.7f, 1.0f, 0.7f, 1.0f), "Advanced Processing");
            
            if (ImGui::Checkbox("Phase Vocoder", &m_guiState.usePhaseVocoder)) {
                m_guiState.processingOptionsChanged = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Phase Vocoder for Quality Reconstruction\n"
                                  "----------------------------------------\n"
                                  "Improves audio quality by proper phase handling:\n\n"
                                  "Analysis:\n"
                                  "  + Track phase continuity across frames\n"
                                  "  + Compute instantaneous frequencies\n"
                                  "  + More accurate frequency detection\n\n"
                                  "Synthesis:\n"
                                  "  + Generate smooth phase transitions\n"
                                  "  + Reduce phase discontinuity artifacts\n"
                                  "  + Artifact-free reconstruction\n\n"
                                  "RECOMMENDED: ON for best quality");
            }
            
            if (ImGui::Checkbox("Multi-Resolution FFT", &m_guiState.useMultiResolution)) {
                m_guiState.processingOptionsChanged = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Multi-Resolution FFT Analysis\n"
                                  "-----------------------------\n"
                                  "Uses different FFT sizes for different frequencies:\n\n"
                                  "  0-500 Hz:   8192 samples (high freq resolution)\n"
                                  "  500-2000 Hz: 4096 samples (balanced)\n"
                                  "  2000-8000 Hz: 2048 samples (faster response)\n"
                                  "  8000+ Hz:   1024 samples (transient response)\n\n"
                                  "Benefits:\n"
                                  "  + Better bass pitch detection\n"
                                  "  + Faster high frequency transients\n"
                                  "  - More complex processing\n\n"
                                  "EXPERIMENTAL: May affect timing sync");
            }
            
            ImGui::EndTabItem();
        }
        
        // Spout Tab
        if (ImGui::BeginTabItem("Spout")) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Spout Names");
            
            ImGui::Text("Sender:");
            ImGui::InputText("##send", m_guiState.pendingSpoutSendName, sizeof(m_guiState.pendingSpoutSendName));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Spout sender name for outputting visual frames.\n"
                                  "TouchDesigner should listen to this name.\n"
                                  "Click 'Apply Names' to activate changes.");
            }
            
            ImGui::Text("Receiver:");
            ImGui::InputText("##recv", m_guiState.pendingSpoutReceiveName, sizeof(m_guiState.pendingSpoutReceiveName));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Spout receiver name for incoming visual frames.\n"
                                  "TouchDesigner should send to this name.\n"
                                  "Click 'Apply Names' to activate changes.");
            }
            
            ImGui::Separator();
            
            // Apply Spout Names button
            if (ImGui::Button("Apply Names")) {
                // Copy pending names to active names
                strncpy(m_guiState.spoutSendName, m_guiState.pendingSpoutSendName, 
                        sizeof(m_guiState.spoutSendName) - 1);
                m_guiState.spoutSendName[sizeof(m_guiState.spoutSendName) - 1] = '\0';
                strncpy(m_guiState.spoutReceiveName, m_guiState.pendingSpoutReceiveName, 
                        sizeof(m_guiState.spoutReceiveName) - 1);
                m_guiState.spoutReceiveName[sizeof(m_guiState.spoutReceiveName) - 1] = '\0';
                m_guiState.spoutNamesChanged = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Apply Spout Names\n"
                                  "------------------\n"
                                  "Applies the new sender and receiver names.\n"
                                  "This will reinitialize the Spout transport.\n\n"
                                  "Current Active Names:\n"
                                  "  Send: %s\n"
                                  "  Recv: %s",
                                  m_guiState.spoutSendName,
                                  m_guiState.spoutReceiveName);
            }
            
            ImGui::Separator();
            ImGui::Checkbox("Send Preview", &m_guiState.showSendPreview);
            ImGui::Checkbox("Recv Preview", &m_guiState.showReceivePreview);
            m_showSend = m_guiState.showSendPreview;
            m_showReceive = m_guiState.showReceivePreview;
            
            ImGui::EndTabItem();
        }
        
        // Display Tab - UI Scaling and display settings
        if (ImGui::BeginTabItem("Display")) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "UI Scaling");
            
            // Auto-scale with window checkbox
            bool prevAutoScale = m_guiState.autoScaleWithWindow;
            ImGui::Checkbox("Auto-scale with Window", &m_guiState.autoScaleWithWindow);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Automatic Window Scaling\n"
                                  "------------------------\n"
                                  "When enabled, UI elements scale proportionally\n"
                                  "when you resize the window.\n\n"
                                  "ON: UI grows/shrinks with window size.\n"
                                  "    Best for flexible window usage.\n\n"
                                  "OFF: UI stays fixed size regardless of window.\n"
                                  "     Manual scale control only.");
            }
            if (prevAutoScale != m_guiState.autoScaleWithWindow) {
                m_guiState.scaleChanged = true;  // Trigger recalculation
            }
            
            // UI Scale slider - manual adjustment
            float prevScale = m_guiState.uiScale;
            ImGui::SliderFloat("UI Scale", &m_guiState.uiScale, 0.5f, 2.0f, "%.2fx");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("UI Scale Factor (Manual)\n"
                                  "-------------------------\n"
                                  "Adjust the base size of all UI elements.\n\n"
                                  "0.5x: Compact UI (more content visible)\n"
                                  "1.0x: Default size\n"
                                  "1.5x: Larger UI (easier to read)\n"
                                  "2.0x: Maximum size\n\n"
                                  "This multiplies with DPI and window scale.\n"
                                  "Current DPI scale: %.2fx\n"
                                  "Current window scale: %.2fx\n"
                                  "Effective scale: %.2fx", 
                                  m_guiState.dpiScale,
                                  m_guiState.windowScale,
                                  m_guiState.effectiveScale);
            }
            
            // Apply scale button or auto-apply
            if (std::abs(prevScale - m_guiState.uiScale) > 0.001f) {
                m_guiState.scaleChanged = true;
            }
            
            // Quick preset buttons
            ImGui::Text("Presets:");
            if (ImGui::Button("0.75x")) { m_guiState.uiScale = 0.75f; m_guiState.scaleChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("1.0x")) { m_guiState.uiScale = 1.0f; m_guiState.scaleChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("1.25x")) { m_guiState.uiScale = 1.25f; m_guiState.scaleChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("1.5x")) { m_guiState.uiScale = 1.5f; m_guiState.scaleChanged = true; }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Scale Info");
            ImGui::Text("Window: %dx%d", m_guiState.windowWidth, m_guiState.windowHeight);
            ImGui::Text("DPI Scale: %.2fx", m_guiState.dpiScale);
            ImGui::Text("Window Scale: %.2fx", m_guiState.windowScale);
            ImGui::Text("User Scale: %.2fx", m_guiState.uiScale);
            ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.5f, 1.0f), "Effective: %.2fx", m_guiState.effectiveScale);
            ImGui::Text("Frame Size: %dx%d", m_frameWidth, m_frameHeight);
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Preview Settings");
            ImGui::Checkbox("Show Send Preview", &m_guiState.showSendPreview);
            ImGui::Checkbox("Show Receive Preview", &m_guiState.showReceivePreview);
            m_showSend = m_guiState.showSendPreview;
            m_showReceive = m_guiState.showReceivePreview;
            
            ImGui::EndTabItem();
        }
        
        // Diagnostics Tab - Logging and diagnostic controls
        if (ImGui::BeginTabItem("Diagnostics")) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Logging");
            
            // Logging enable/disable with crash-safe behavior
            if (ImGui::Checkbox("Enable Logging", &m_guiState.loggingEnabled)) {
                m_guiState.loggingStateChanged = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Diagnostic Logging\n"
                                  "-----------------\n"
                                  "When enabled, writes diagnostic data to file.\n"
                                  "Uses immediate flush for crash-safety.\n\n"
                                  "Log file: diagnostic_log.csv\n\n"
                                  "Captures: timestamps, input levels,\n"
                                  "FFT metrics, encoding values, transport status.");
            }
            
            if (m_guiState.loggingEnabled) {
                ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "Logging ACTIVE");
            } else {
                ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "Logging OFF");
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Visual Overlays");
            
            ImGui::Checkbox("Show Frequency Grid", &m_guiState.showFrequencyGrid);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Frequency Grid Overlay\n"
                                  "---------------------\n"
                                  "Shows horizontal lines on preview at musical note\n"
                                  "boundaries. Useful for verifying frequency mapping.\n\n"
                                  "Lines show: A1, A2, A3, A4 (440Hz), A5, A6, A7");
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Pipeline Debug Info");
            
            // Frame and buffer metrics
            ImGui::Text("Frame Processing:");
            ImGui::Text("  FFT Time: %.3f ms", m_guiState.fftTimeMs);
            ImGui::Text("  Encode Time: %.3f ms", m_guiState.encodeTimeMs);
            ImGui::Text("  Transport Time: %.3f ms", m_guiState.transportTimeMs);
            
            ImGui::Text("Buffer Status:");
            ImGui::Text("  Audio Buffer: %d / %d", m_guiState.audioBufferUsed, m_guiState.audioBufferSize);
            ImGui::Text("  Frame Buffer: %d / %d", m_guiState.frameBufferUsed, m_guiState.frameBufferSize);
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "TD Clipping Prevention");
            
            // Headroom indicator
            ImVec4 headroomColor = (m_guiState.headroomAlert) 
                ? ImVec4(1.0f, 0.2f, 0.2f, 1.0f)  // Red when alert
                : (m_guiState.headroomWarning > 0.5f)
                    ? ImVec4(1.0f, 0.8f, 0.2f, 1.0f)  // Yellow when warning
                    : ImVec4(0.2f, 1.0f, 0.2f, 1.0f); // Green when safe
            ImGui::TextColored(headroomColor, "Headroom: %.0f%%", (1.0f - m_guiState.headroomWarning) * 100.0f);
            if (m_guiState.headroomAlert) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "[CLIP WARNING]");
            }
            ImGui::Text("  Max Saturation: %.1f%%", m_guiState.diagMaxSaturation * 100.0f);
            
            ImGui::Checkbox("Enable Soft Clip", &m_guiState.enableSoftClip);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Compresses values approaching 1.0 to prevent hard clipping in TouchDesigner");
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Burst Logging (to CSV file)");
            
            ImGui::Checkbox("Enable Burst Logging", &m_guiState.burstMetricsEnabled);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Log rolling averages to CSV every N frames\\nRequires logging to be enabled");
            }
            
            if (m_guiState.burstMetricsEnabled) {
                ImGui::SliderInt("Log Interval", &m_guiState.burstInterval, 10, 500);
                ImGui::Text("Bursts logged: %d", m_guiState.burstCount);
                if (!m_guiState.loggingEnabled) {
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.2f, 1.0f), "[Enable logging first!]");
                }
            }
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.9f, 1.0f), "Rolling 2-Second Averages");
            
            // Audio levels
            ImGui::Text("Input:  L=%.4f R=%.4f", m_guiState.rolling.inputPeakL, m_guiState.rolling.inputPeakR);
            ImGui::Text("Output: L=%.4f R=%.4f", m_guiState.rolling.outputPeakL, m_guiState.rolling.outputPeakR);
            
            // Quality indicator
            float gainDiff = 0.0f;
            if (m_guiState.rolling.inputPeakL > 0.0001f) {
                gainDiff = 20.0f * std::log10(m_guiState.rolling.outputPeakL / m_guiState.rolling.inputPeakL);
            }
            ImGui::Text("Gain Diff: %.1f dB  Delta: %.4f", gainDiff, m_guiState.rolling.inputOutputDelta);
            ImGui::Text("Est. SNR: %.1f dB", m_guiState.rolling.snrDb);
            
            // HSV tracking
            float hueDiff = std::abs(m_guiState.rolling.sentHue - m_guiState.rolling.recvHue);
            float satDiff = std::abs(m_guiState.rolling.sentSat - m_guiState.rolling.recvSat);
            ImGui::Text("Hue:  Sent=%.3f Recv=%.3f (diff=%.3f)", 
                m_guiState.rolling.sentHue, m_guiState.rolling.recvHue, hueDiff);
            ImGui::Text("Sat:  Sent=%.3f Recv=%.3f (diff=%.3f)", 
                m_guiState.rolling.sentSat, m_guiState.rolling.recvSat, satDiff);
            
            // Timing
            ImGui::Text("Timing: FFT=%.2f Enc=%.2f Trans=%.2f ms", 
                m_guiState.rolling.fftTimeMs, m_guiState.rolling.encodeTimeMs, m_guiState.rolling.transportTimeMs);
            
            // Dominant frequency
            ImGui::Text("Dominant Freq: %.0f Hz", m_guiState.rolling.dominantFreq);
            
            ImGui::EndTabItem();
        }
        
        ImGui::EndTabBar();
    }
    
    ImGui::End();
    
    // Preview windows - proportional sizing based on available space
    // Calculate available space after control panel
    float availableWidth = windowWidth - controlPanelWidth - margin * 3;
    float availableHeight = windowHeight - margin * 2;
    
    // Calculate preview size - fit both previews side by side if showing both
    int numPreviews = (m_showSend ? 1 : 0) + (m_showReceive ? 1 : 0);
    float previewGap = 10.0f * scale;
    
    // Window chrome takes space
    float windowPadding = 16.0f;  // ImGui window padding (not scaled - it's handled by style)
    float titleBarHeight = ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.y * 2;
    
    // Maximum preview size based on available space
    float maxPreviewWidth = (numPreviews > 1) 
        ? (availableWidth - previewGap) / 2.0f - windowPadding
        : availableWidth - windowPadding;
    float maxPreviewHeight = availableHeight - titleBarHeight - windowPadding * 2;
    
    // Maintain aspect ratio of frame while fitting in available space
    float frameAspect = static_cast<float>(m_frameWidth) / static_cast<float>(m_frameHeight);
    float previewWidth, previewHeight;
    
    // Fit within available space maintaining aspect ratio - use as much space as possible
    if (maxPreviewWidth / maxPreviewHeight > frameAspect) {
        // Height limited - use full height
        previewHeight = std::max(maxPreviewHeight, 80.0f);
        previewWidth = previewHeight * frameAspect;
    } else {
        // Width limited - use full width
        previewWidth = std::max(maxPreviewWidth, 80.0f);
        previewHeight = previewWidth / frameAspect;
    }
    
    // Ensure minimum size (absolute minimums)
    float minPreviewSize = 64.0f;
    previewWidth = std::max(previewWidth, minPreviewSize);
    previewHeight = std::max(previewHeight, minPreviewSize);
    
    // Position previews to the right of control panel
    float previewX = controlPanelWidth + margin * 2;
    float previewY = margin;
    
    // Calculate the window size including chrome
    float previewWinWidth = previewWidth + windowPadding;
    float previewWinHeight = previewHeight + titleBarHeight + windowPadding;
    
    if (m_showSend) {
        ImGui::SetNextWindowPos(ImVec2(previewX, previewY), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(previewWinWidth, previewWinHeight), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(80.0f, 80.0f + titleBarHeight),  // Minimum size (absolute)
            ImVec2(windowWidth - controlPanelWidth - margin * 3, windowHeight - margin * 2)  // Max
        );
        
        ImGui::Begin("Send", &m_guiState.showSendPreview);
        // Use available content region for image
        ImVec2 contentSize = ImGui::GetContentRegionAvail();
        float imgWidth = contentSize.x;
        float imgHeight = contentSize.y;
        // Maintain aspect ratio
        if (imgWidth / imgHeight > frameAspect) {
            imgWidth = imgHeight * frameAspect;
        } else {
            imgHeight = imgWidth / frameAspect;
        }
        // Ensure non-negative
        imgWidth = std::max(imgWidth, 1.0f);
        imgHeight = std::max(imgHeight, 1.0f);
        
        // Get image position for grid overlay
        ImVec2 imgPos = ImGui::GetCursorScreenPos();
        ImGui::Image((ImTextureID)(intptr_t)m_sendTextureId, ImVec2(imgWidth, imgHeight));
        
        // Draw frequency grid overlay if enabled
        if (m_guiState.showFrequencyGrid) {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            
            // Get frequency range from GUI state
            float minFreq = std::max(1.0f, m_guiState.frequencyMin);
            float maxFreq = std::max(minFreq + 1.0f, m_guiState.frequencyMax);
            
            // Generate frequency grid lines based on range (logarithmic spacing)
            std::vector<float> gridFreqs;
            float decade = 10.0f;
            while (decade <= maxFreq) {
                for (float mult : {1.0f, 2.0f, 5.0f}) {
                    float freq = decade * mult;
                    if (freq >= minFreq && freq <= maxFreq) {
                        gridFreqs.push_back(freq);
                    }
                }
                decade *= 10.0f;
            }
            
            ImU32 gridColor = IM_COL32(255, 255, 0, 128);  // Yellow semi-transparent
            ImU32 textColor = IM_COL32(255, 255, 0, 200);
            
            for (float freq : gridFreqs) {
                float normalizedY;
                
                if (m_guiState.useLogYMapping) {
                    // Log Y mapping - frequency to normalized position
                    float logMin = std::log10(minFreq);
                    float logMax = std::log10(maxFreq);
                    float logRange = logMax - logMin;
                    float logFreq = std::log10(freq);
                    normalizedY = (logRange > 0.001f) ? (logFreq - logMin) / logRange : 0.5f;
                } else {
                    // Linear Y mapping - bin index based
                    // Approximate: freq maps to bin, bin maps to row
                    int fftSize = m_guiState.getFFTSize();
                    int sampleRate = 48000;  // Assume 48kHz, could get from guiState
                    float freqPerBin = static_cast<float>(sampleRate) / fftSize;
                    int bin = static_cast<int>(freq / freqPerBin);
                    int numBins = fftSize / 2 + 1;
                    normalizedY = static_cast<float>(bin) / numBins;
                }
                
                // Calculate pixel Y (low freq at bottom = high Y)
                float pixelY = imgPos.y + (1.0f - normalizedY) * imgHeight;
                
                // Draw horizontal line
                drawList->AddLine(
                    ImVec2(imgPos.x, pixelY),
                    ImVec2(imgPos.x + imgWidth, pixelY),
                    gridColor, 1.0f
                );
                
                // Label with Hz value
                char label[32];
                if (freq >= 1000.0f) {
                    snprintf(label, sizeof(label), "%.1fk", freq / 1000.0f);
                } else {
                    snprintf(label, sizeof(label), "%.0f", freq);
                }
                drawList->AddText(ImVec2(imgPos.x + 2, pixelY - 7), textColor, label);
            }
        }
        ImGui::End();
        m_showSend = m_guiState.showSendPreview;
    }
    
    if (m_showReceive) {
        float recvX = m_showSend ? (previewX + previewWinWidth + previewGap) : previewX;
        ImGui::SetNextWindowPos(ImVec2(recvX, previewY), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(previewWinWidth, previewWinHeight), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(80.0f, 80.0f + titleBarHeight),  // Minimum size (absolute)
            ImVec2(windowWidth - controlPanelWidth - margin * 3, windowHeight - margin * 2)  // Max
        );
        
        ImGui::Begin("Receive", &m_guiState.showReceivePreview);
        // Use available content region for image
        ImVec2 contentSize = ImGui::GetContentRegionAvail();
        float imgWidth = contentSize.x;
        float imgHeight = contentSize.y;
        // Maintain aspect ratio
        if (imgWidth / imgHeight > frameAspect) {
            imgWidth = imgHeight * frameAspect;
        } else {
            imgHeight = imgWidth / frameAspect;
        }
        // Ensure non-negative
        imgWidth = std::max(imgWidth, 1.0f);
        imgHeight = std::max(imgHeight, 1.0f);
        ImGui::Image((ImTextureID)(intptr_t)m_receiveTextureId, ImVec2(imgWidth, imgHeight));
        ImGui::End();
        m_showReceive = m_guiState.showReceivePreview;
    }
    
    // Render ImGui
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void VisualDisplay::renderQuad(unsigned int textureId, float x, float y, float w, float h) {
    // Normalize coordinates to 0-1 range based on window size
    float nx = x / m_windowWidth;
    float ny = y / m_windowHeight;
    float nw = w / m_windowWidth;
    float nh = h / m_windowHeight;
    
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textureId);
    
    glUniform4f(m_transformLoc, nx, ny, nw, nh);
    
    glBindVertexArray(m_quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

void VisualDisplay::render() {
    if (!m_initialized) return;
    
    glfwMakeContextCurrent(m_window);
    
    // Get framebuffer size for proper rendering
    int fbWidth, fbHeight;
    glfwGetFramebufferSize(m_window, &fbWidth, &fbHeight);
    
    glViewport(0, 0, fbWidth, fbHeight);
    glClearColor(0.15f, 0.15f, 0.18f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    
    // Render GUI (includes preview windows)
    renderGUI();
    
    glfwSwapBuffers(m_window);
}

bool VisualDisplay::shouldClose() const {
    return m_window && glfwWindowShouldClose(m_window);
}

void VisualDisplay::pollEvents() {
    glfwPollEvents();
}

} // namespace avrt
