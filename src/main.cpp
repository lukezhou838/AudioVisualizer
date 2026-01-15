// Audio Visualizer - GUI Entry Point
// Win32 Application

#include "app.h"

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;
    
    // Initialize COM for folder browser
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    
    AudioVisualApp app(hInstance);
    
    if (!app.initialize()) {
        CoUninitialize();
        return 1;
    }
    
    int result = app.run();
    
    CoUninitialize();
    return result;
}
