#include "app.h"
#include "audio_processor.h"
#include <sstream>
#include <iomanip>

class AudioVisualApp::Impl {
public:
    AudioData audioData;
    AudioVisualProcessor processor;
    bool hasAudioData = false;
    
    Impl() : processor(4096, 1024) {}
};

AudioVisualApp::AudioVisualApp(HINSTANCE hInstance)
    : m_hInstance(hInstance)
    , m_hwnd(nullptr)
    , m_logEdit(nullptr)
    , m_browseAudioBtn(nullptr)
    , m_browseImageDirBtn(nullptr)
    , m_convertToImagesBtn(nullptr)
    , m_convertToAudioBtn(nullptr)
    , m_impl(std::make_unique<Impl>())
{
}

AudioVisualApp::~AudioVisualApp() = default;

bool AudioVisualApp::initialize() {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = m_hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"AudioVisualizerClass";
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    
    if (!RegisterClassExW(&wc)) {
        MessageBoxW(nullptr, L"Failed to register window class", L"Error", MB_OK | MB_ICONERROR);
        return false;
    }
    
    m_hwnd = CreateWindowExW(
        0,
        L"AudioVisualizerClass",
        L"Audio Visualizer - EXR Image Sequence",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        750, 550,
        nullptr,
        nullptr,
        m_hInstance,
        this
    );
    
    if (!m_hwnd) {
        MessageBoxW(nullptr, L"Failed to create window", L"Error", MB_OK | MB_ICONERROR);
        return false;
    }
    
    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);
    
    return true;
}

int AudioVisualApp::run() {
    MSG msg = {};
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK AudioVisualApp::windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AudioVisualApp* app = nullptr;
    
    if (msg == WM_NCCREATE) {
        CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
        app = static_cast<AudioVisualApp*>(cs->lpCreateParams);
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    } else {
        app = reinterpret_cast<AudioVisualApp*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    }
    
    if (app) {
        return app->handleMessage(hwnd, msg, wParam, lParam);
    }
    
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

LRESULT AudioVisualApp::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            HFONT hFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            
            HFONT hFontBold = CreateFontW(16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            
            int y = 15;
            
            // Title
            HWND title = CreateWindowW(L"STATIC", L"Audio ↔ EXR Image Sequence Converter",
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                10, y, 710, 25, hwnd, nullptr, m_hInstance, nullptr);
            SendMessage(title, WM_SETFONT, (WPARAM)hFontBold, TRUE);
            y += 30;
            
            // Description
            HWND desc = CreateWindowW(L"STATIC", 
                L"Converts audio to 32-bit EXR sequence (1280x1024 packed format, no metadata)",
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                10, y, 710, 20, hwnd, nullptr, m_hInstance, nullptr);
            SendMessage(desc, WM_SETFONT, (WPARAM)hFont, TRUE);
            y += 40;
            
            // Audio to Images section
            HWND section1 = CreateWindowW(L"STATIC", L"─── AUDIO TO IMAGE SEQUENCE ───",
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                10, y, 710, 20, hwnd, nullptr, m_hInstance, nullptr);
            SendMessage(section1, WM_SETFONT, (WPARAM)hFontBold, TRUE);
            y += 30;
            
            m_browseAudioBtn = CreateWindowW(L"BUTTON", L"1. Browse Audio File (.wav)",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                50, y, 280, 35, hwnd, (HMENU)ID_BROWSE_AUDIO, m_hInstance, nullptr);
            SendMessage(m_browseAudioBtn, WM_SETFONT, (WPARAM)hFont, TRUE);
            
            m_convertToImagesBtn = CreateWindowW(L"BUTTON", L"2. Convert to EXR Sequence",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_DISABLED,
                400, y, 280, 35, hwnd, (HMENU)ID_CONVERT_TO_IMAGES, m_hInstance, nullptr);
            SendMessage(m_convertToImagesBtn, WM_SETFONT, (WPARAM)hFont, TRUE);
            y += 60;
            
            // Images to Audio section
            HWND section2 = CreateWindowW(L"STATIC", L"─── IMAGE SEQUENCE TO AUDIO ───",
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                10, y, 710, 20, hwnd, nullptr, m_hInstance, nullptr);
            SendMessage(section2, WM_SETFONT, (WPARAM)hFontBold, TRUE);
            y += 30;
            
            m_browseImageDirBtn = CreateWindowW(L"BUTTON", L"1. Browse EXR Folder",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                50, y, 280, 35, hwnd, (HMENU)ID_BROWSE_IMAGE_DIR, m_hInstance, nullptr);
            SendMessage(m_browseImageDirBtn, WM_SETFONT, (WPARAM)hFont, TRUE);
            
            m_convertToAudioBtn = CreateWindowW(L"BUTTON", L"2. Convert to Audio (.wav)",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_DISABLED,
                400, y, 280, 35, hwnd, (HMENU)ID_CONVERT_TO_AUDIO, m_hInstance, nullptr);
            SendMessage(m_convertToAudioBtn, WM_SETFONT, (WPARAM)hFont, TRUE);
            y += 60;
            
            // Status log
            HWND statusTitle = CreateWindowW(L"STATIC", L"Status Log:",
                WS_CHILD | WS_VISIBLE,
                15, y, 100, 20, hwnd, nullptr, m_hInstance, nullptr);
            SendMessage(statusTitle, WM_SETFONT, (WPARAM)hFontBold, TRUE);
            y += 25;
            
            m_logEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                15, y, 700, 180, hwnd, nullptr, m_hInstance, nullptr);
            SendMessage(m_logEdit, WM_SETFONT, (WPARAM)hFont, TRUE);
            
            updateStatus(L"Ready. Load an audio file or browse to an EXR image sequence folder.");
            updateStatus(L"");
            updateStatus(L"Format: 2 bins/row | X=section+pan | Y=bin_pairs | H=freq | S=phase | V=amp");
            return 0;
        }
        
        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case ID_BROWSE_AUDIO: onBrowseAudio(); break;
                case ID_BROWSE_IMAGE_DIR: onBrowseImageDir(); break;
                case ID_CONVERT_TO_IMAGES: onConvertToImages(); break;
                case ID_CONVERT_TO_AUDIO: onConvertToAudio(); break;
            }
            return 0;
        }
        
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

void AudioVisualApp::onBrowseAudio() {
    std::string filename = openFileDialog(
        "WAV Files (*.wav)\0*.wav\0All Files (*.*)\0*.*\0",
        "Select Audio File"
    );
    
    if (!filename.empty()) {
        m_audioFile = filename;
        updateStatus(L"Loading audio file: " + stringToWide(filename));
        
        try {
            m_impl->audioData = WavReader::readFile(filename);
            m_impl->hasAudioData = true;
            
            std::wstringstream ss;
            ss << L"Audio loaded successfully!\r\n";
            ss << L"  Sample Rate: " << m_impl->audioData.sampleRate << L" Hz\r\n";
            ss << L"  Duration: " << std::fixed << std::setprecision(2) << m_impl->audioData.duration << L" seconds\r\n";
            ss << L"  Samples: " << m_impl->audioData.totalSamples;
            updateStatus(ss.str());
            
            EnableWindow(m_convertToImagesBtn, TRUE);
        }
        catch (const std::exception& e) {
            updateStatus(L"Error loading audio: " + stringToWide(e.what()));
            m_impl->hasAudioData = false;
            EnableWindow(m_convertToImagesBtn, FALSE);
        }
    }
}

void AudioVisualApp::onBrowseImageDir() {
    std::string folder = openFolderDialog("Select EXR Image Sequence Folder");
    
    if (!folder.empty()) {
        m_imageDir = folder;
        updateStatus(L"Selected image folder: " + stringToWide(folder));
        EnableWindow(m_convertToAudioBtn, TRUE);
    }
}

void AudioVisualApp::onConvertToImages() {
    if (!m_impl->hasAudioData) {
        updateStatus(L"No audio data loaded.");
        return;
    }
    
    std::string outputDir = saveFolderDialog("Select Output Folder for EXR Sequence");
    
    if (outputDir.empty()) {
        updateStatus(L"Conversion cancelled.");
        return;
    }
    
    updateStatus(L"Converting audio to EXR image sequence...");
    updateStatus(L"Output folder: " + stringToWide(outputDir));
    
    try {
        size_t numFrames = m_impl->processor.audioToImageSequence(m_impl->audioData, outputDir);
        
        std::wstringstream ss;
        ss << L"Conversion complete!\r\n";
        ss << L"  Generated " << numFrames << L" EXR frames\r\n";
        ss << L"  Image size: " << m_impl->processor.getImageWidth() << L" x " << m_impl->processor.getImageHeight() << L"\r\n";
        ss << L"  FFT size: " << m_impl->processor.getFFTSize() << L"\r\n";
        ss << L"  Hop size: " << m_impl->processor.getHopSize() << L"\r\n";
        ss << L"  Bins per row: " << m_impl->processor.getBinsPerRow() << L" (no metadata stored)";
        updateStatus(ss.str());
    }
    catch (const std::exception& e) {
        updateStatus(L"Error during conversion: " + stringToWide(e.what()));
    }
}

void AudioVisualApp::onConvertToAudio() {
    if (m_imageDir.empty()) {
        updateStatus(L"No image folder selected.");
        return;
    }
    
    // Get output filename
    char filename[MAX_PATH] = "";
    OPENFILENAMEA ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = "WAV Files (*.wav)\0*.wav\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = "Save Audio As";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "wav";
    
    if (!GetSaveFileNameA(&ofn)) {
        updateStatus(L"Save cancelled.");
        return;
    }
    
    std::string outputFile = filename;
    
    updateStatus(L"Converting EXR image sequence to audio...");
    updateStatus(L"Input folder: " + stringToWide(m_imageDir));
    
    try {
        AudioData audio = m_impl->processor.imageSequenceToAudio(m_imageDir);
        
        std::wstringstream ss;
        ss << L"Reconstruction complete!\r\n";
        ss << L"  Duration: " << std::fixed << std::setprecision(2) << audio.duration << L" seconds\r\n";
        ss << L"  Samples: " << audio.totalSamples;
        updateStatus(ss.str());
        
        updateStatus(L"Saving audio file: " + stringToWide(outputFile));
        
        if (WavReader::writeFile(outputFile, audio)) {
            updateStatus(L"Audio saved successfully!");
        } else {
            updateStatus(L"Error saving audio file.");
        }
    }
    catch (const std::exception& e) {
        updateStatus(L"Error during conversion: " + stringToWide(e.what()));
    }
}

void AudioVisualApp::updateStatus(const std::wstring& message) {
    int len = GetWindowTextLengthW(m_logEdit);
    std::wstring newText = message + L"\r\n";
    SendMessageW(m_logEdit, EM_SETSEL, len, len);
    SendMessageW(m_logEdit, EM_REPLACESEL, FALSE, (LPARAM)newText.c_str());
    SendMessageW(m_logEdit, EM_SCROLLCARET, 0, 0);
}

std::string AudioVisualApp::openFileDialog(const char* filter, const char* title) {
    char filename[MAX_PATH] = "";
    
    OPENFILENAMEA ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    
    if (GetOpenFileNameA(&ofn)) {
        return std::string(filename);
    }
    return "";
}

std::string AudioVisualApp::openFolderDialog(const char* title) {
    char path[MAX_PATH] = "";
    
    BROWSEINFOA bi = {};
    bi.hwndOwner = m_hwnd;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    
    LPITEMIDLIST pidl = SHBrowseForFolderA(&bi);
    if (pidl) {
        SHGetPathFromIDListA(pidl, path);
        CoTaskMemFree(pidl);
        return std::string(path);
    }
    return "";
}

std::string AudioVisualApp::saveFolderDialog(const char* title) {
    return openFolderDialog(title);
}

std::wstring AudioVisualApp::stringToWide(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    std::wstring result(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &result[0], size);
    result.resize(size - 1);
    return result;
}
