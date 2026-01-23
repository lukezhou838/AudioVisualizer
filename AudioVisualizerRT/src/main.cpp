#include "Application.h"
#include "ConfigManager.h"
#include <iostream>
#include <csignal>

// Global application pointer for signal handling
static avrt::Application* g_app = nullptr;

void signalHandler(int signal) {
    std::cout << "\nReceived signal " << signal << ", stopping...\n";
    if (g_app) {
        g_app->stop();
    }
}

int main(int argc, char* argv[]) {
    std::cout << "AudioVisualizerRT v1.0\n";
    std::cout << "Real-time Audio to Visual Converter with CUDA FFT\n\n";
    
    // Parse command line
    avrt::ProcessingSettings settings;
    int inputDevice = -1;
    int outputDevice = -1;
    std::string sendName = "AudioVisualizerRT";
    std::string receiveName = "AudioVisualizerRT_Return";
    
    if (!avrt::ConfigManager::parseCommandLine(argc, argv, settings, 
                                                inputDevice, outputDevice,
                                                sendName, receiveName)) {
        return 0;  // Help was printed or device list requested
    }
    
    // Set up signal handler
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);
    
    // Create and run application
    avrt::Application app;
    g_app = &app;
    
    if (!app.initialize(settings, inputDevice, outputDevice, sendName, receiveName)) {
        std::cerr << "Failed to initialize application" << std::endl;
        return 1;
    }
    
    app.run();
    
    g_app = nullptr;
    return 0;
}
