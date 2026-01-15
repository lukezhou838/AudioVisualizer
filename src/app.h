#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <string>
#include <memory>

class AudioVisualApp {
public:
    AudioVisualApp(HINSTANCE hInstance);
    ~AudioVisualApp();
    
    bool initialize();
    int run();
    
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    
private:
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    
    void onBrowseAudio();
    void onBrowseImageDir();
    void onConvertToImages();
    void onConvertToAudio();
    
    void updateStatus(const std::wstring& message);
    
    std::string openFileDialog(const char* filter, const char* title);
    std::string openFolderDialog(const char* title);
    std::string saveFolderDialog(const char* title);
    std::wstring stringToWide(const std::string& str);
    
    HINSTANCE m_hInstance;
    HWND m_hwnd;
    HWND m_logEdit;
    
    HWND m_browseAudioBtn;
    HWND m_browseImageDirBtn;
    HWND m_convertToImagesBtn;
    HWND m_convertToAudioBtn;
    
    std::string m_audioFile;
    std::string m_imageDir;
    
    class Impl;
    std::unique_ptr<Impl> m_impl;
    
    enum ButtonIDs {
        ID_BROWSE_AUDIO = 1001,
        ID_BROWSE_IMAGE_DIR,
        ID_CONVERT_TO_IMAGES,
        ID_CONVERT_TO_AUDIO
    };
};
