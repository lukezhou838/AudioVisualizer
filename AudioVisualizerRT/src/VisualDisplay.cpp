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

namespace avrt {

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
    
    // Initialize GLFW
    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        return false;
    }
    
    // Disable DPI scaling - we want exact pixel sizes
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_FALSE);
    
    // Create window with OpenGL 3.3 Core Profile
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    
    // Fit window to 1280x800 screen - leave space for taskbar
    m_windowWidth = 1260;
    m_windowHeight = 740;
    
    m_window = glfwCreateWindow(m_windowWidth, m_windowHeight, title, nullptr, nullptr);
    if (!m_window) {
        std::cerr << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        return false;
    }
    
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
    
    // Initialize ImGui
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    
    // Load a larger font for better readability - 20px base size
    io.Fonts->AddFontDefault();
    ImFontConfig fontConfig;
    fontConfig.SizePixels = 20.0f;
    io.Fonts->AddFontDefault(&fontConfig);
    io.FontDefault = io.Fonts->Fonts[1];  // Use the larger font as default
    
    // Setup ImGui style with larger elements
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.ScrollbarSize = 20.0f;
    style.GrabMinSize = 16.0f;
    style.FramePadding = ImVec2(8, 6);
    style.ItemSpacing = ImVec2(12, 8);
    style.WindowPadding = ImVec2(12, 12);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.1f, 0.1f, 0.12f, 0.98f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.2f, 0.2f, 0.25f, 1.0f);
    style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.4f, 0.6f, 0.9f, 1.0f);
    style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.5f, 0.7f, 1.0f, 1.0f);
    
    // Setup Platform/Renderer backends
    ImGui_ImplGlfw_InitForOpenGL(m_window, true);
    ImGui_ImplOpenGL3_Init("#version 330");
    
    m_initialized = true;
    std::cout << "Display initialized: " << m_windowWidth << "x" << m_windowHeight << std::endl;
    
    return true;
}

void VisualDisplay::shutdown() {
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
    // Start ImGui frame
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    
    // Options for dropdowns
    static const char* fftSizeLabels[] = { "256", "512", "1024", "2048", "4096", "8192" };
    static const char* hopSizeLabels[] = { "256", "512", "1024", "2048", "4096" };
    static const char* imageSizeLabels[] = { "64", "128", "256", "512", "1024" };
    static const char* windowLabels[] = { "Hanning", "Hamming", "Blackman", "FlatTop" };
    static const char* bprLabels[] = { "1", "2", "4", "8", "16", "32", "64", "128" };
    
    // Main control panel
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(420, 720), ImGuiCond_FirstUseEver);
    
    ImGui::Begin("AudioVisualizerRT", nullptr, ImGuiWindowFlags_NoCollapse);
    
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
    
    // Input level meters
    ImGui::Text("Input Levels:");
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.2f, 0.8f, 0.2f, 1.0f));
    ImGui::ProgressBar(m_guiState.inputLevelL, ImVec2(-1, 18), "L");
    ImGui::ProgressBar(m_guiState.inputLevelR, ImVec2(-1, 18), "R");
    ImGui::PopStyleColor();
    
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
            ImGui::Combo("Hop Size", &m_guiState.hopSizeIndex, hopSizeLabels, IM_ARRAYSIZE(hopSizeLabels));
            ImGui::Combo("Image Size", &m_guiState.imageSizeIndex, imageSizeLabels, IM_ARRAYSIZE(imageSizeLabels));
            ImGui::Combo("Window", &m_guiState.windowFunction, windowLabels, IM_ARRAYSIZE(windowLabels));
            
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
                if (ImGui::Button("Apply & Restart", ImVec2(-1, 35))) {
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
            ImGui::SliderFloat("Min Freq", &m_guiState.frequencyMin, 10.0f, 1000.0f, "%.0f Hz");
            ImGui::SliderFloat("Max Freq", &m_guiState.frequencyMax, 1000.0f, 22000.0f, "%.0f Hz");
            ImGui::SliderFloat("dB Floor", &m_guiState.minDb, -120.0f, -20.0f, "%.0f dB");
            ImGui::Checkbox("Log Frequency", &m_guiState.useLogFrequency);
            
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Smoothing");
            ImGui::SliderFloat("Attack", &m_guiState.attackSmoothing, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Release", &m_guiState.releaseSmoothing, 0.0f, 1.0f, "%.2f");
            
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
            ImGui::SliderFloat("Out Gain", &m_guiState.outputGain, 0.0f, 4.0f, "%.2f");
            ImGui::Checkbox("Bypass", &m_guiState.bypassProcessing);
            
            ImGui::EndTabItem();
        }
        
        // Spout Tab
        if (ImGui::BeginTabItem("Spout")) {
            ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "Spout Names");
            
            ImGui::Text("Sender:");
            ImGui::InputText("##send", m_guiState.spoutSendName, sizeof(m_guiState.spoutSendName));
            
            ImGui::Text("Receiver:");
            ImGui::InputText("##recv", m_guiState.spoutReceiveName, sizeof(m_guiState.spoutReceiveName));
            
            ImGui::Separator();
            ImGui::Checkbox("Send Preview", &m_guiState.showSendPreview);
            ImGui::Checkbox("Recv Preview", &m_guiState.showReceivePreview);
            m_showSend = m_guiState.showSendPreview;
            m_showReceive = m_guiState.showReceivePreview;
            
            ImGui::EndTabItem();
        }
        
        ImGui::EndTabBar();
    }
    
    ImGui::End();
    
    // Preview windows
    float previewX = 445;
    float previewY = 10;
    float maxPreviewSize = 380.0f;
    float previewScale = std::min(1.0f, maxPreviewSize / static_cast<float>(m_frameWidth));
    float previewWidth = static_cast<float>(m_frameWidth) * previewScale;
    float previewHeight = static_cast<float>(m_frameHeight) * previewScale;
    
    if (m_showSend) {
        ImGui::SetNextWindowPos(ImVec2(previewX, previewY), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(previewWidth + 20, previewHeight + 45), ImGuiCond_FirstUseEver);
        ImGui::Begin("Send", &m_guiState.showSendPreview, ImGuiWindowFlags_NoResize);
        ImGui::Image((ImTextureID)(intptr_t)m_sendTextureId, ImVec2(previewWidth, previewHeight));
        ImGui::End();
        m_showSend = m_guiState.showSendPreview;
    }
    
    if (m_showReceive) {
        ImGui::SetNextWindowPos(ImVec2(previewX + previewWidth + 30, previewY), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(previewWidth + 20, previewHeight + 45), ImGuiCond_FirstUseEver);
        ImGui::Begin("Receive", &m_guiState.showReceivePreview, ImGuiWindowFlags_NoResize);
        ImGui::Image((ImTextureID)(intptr_t)m_receiveTextureId, ImVec2(previewWidth, previewHeight));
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
