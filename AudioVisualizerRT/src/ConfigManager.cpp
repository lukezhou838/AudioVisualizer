#include "ConfigManager.h"
#include "AudioEngine.h"
#include "SpoutTransport.h"
#include <iostream>
#include <sstream>
#include <cstring>

namespace avrt {

bool ConfigManager::loadConfig(const std::string& filename, ProcessingSettings& settings) {
    std::ifstream file(filename);
    if (!file.is_open()) return false;
    
    std::string line;
    while (std::getline(file, line)) {
        // Skip comments and empty lines
        if (line.empty() || line[0] == '#') continue;
        
        std::istringstream iss(line);
        std::string key;
        if (std::getline(iss, key, '=')) {
            std::string value;
            if (std::getline(iss, value)) {
                // Trim whitespace
                while (!key.empty() && isspace(key.back())) key.pop_back();
                while (!value.empty() && isspace(value.front())) value.erase(0, 1);
                
                if (key == "fftSize") settings.fftSize = std::stoi(value);
                else if (key == "hopSize") settings.hopSize = std::stoi(value);
                else if (key == "imageWidth") settings.imageWidth = std::stoi(value);
                else if (key == "imageHeight") settings.imageHeight = std::stoi(value);
                else if (key == "sampleRate") settings.sampleRate = std::stoi(value);
                else if (key == "windowFunction") settings.windowFunction = std::stoi(value);
                else if (key == "transportMode") settings.transportMode = std::stoi(value);
                else if (key == "showSendDisplay") settings.showSendDisplay = (value == "true" || value == "1");
                else if (key == "showReceiveDisplay") settings.showReceiveDisplay = (value == "true" || value == "1");
            }
        }
    }
    
    return true;
}

bool ConfigManager::saveConfig(const std::string& filename, const ProcessingSettings& settings) {
    std::ofstream file(filename);
    if (!file.is_open()) return false;
    
    file << "# AudioVisualizerRT Configuration\n";
    file << "fftSize = " << settings.fftSize << "\n";
    file << "hopSize = " << settings.hopSize << "\n";
    file << "imageWidth = " << settings.imageWidth << "\n";
    file << "imageHeight = " << settings.imageHeight << "\n";
    file << "sampleRate = " << settings.sampleRate << "\n";
    file << "windowFunction = " << settings.windowFunction << "\n";
    file << "transportMode = " << settings.transportMode << "\n";
    file << "showSendDisplay = " << (settings.showSendDisplay ? "true" : "false") << "\n";
    file << "showReceiveDisplay = " << (settings.showReceiveDisplay ? "true" : "false") << "\n";
    
    return true;
}

bool ConfigManager::parseCommandLine(int argc, char* argv[], ProcessingSettings& settings,
                                      int& inputDevice, int& outputDevice,
                                      std::string& sendName, std::string& receiveName) {
    inputDevice = -1;
    outputDevice = -1;
    sendName = "AudioVisualizerRT";
    receiveName = "AudioVisualizerRT_Return";
    
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return false;
        }
        else if (arg == "--list-devices") {
            printDevices();
            return false;
        }
        else if (arg == "--list-spout") {
            printSpoutSenders();
            return false;
        }
        else if (arg == "--loopback") {
            // Loopback mode: receiver listens to our own sender
            settings.loopbackTest = true;
        }
        else if ((arg == "-i" || arg == "--input") && i + 1 < argc) {
            inputDevice = std::stoi(argv[++i]);
        }
        else if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputDevice = std::stoi(argv[++i]);
        }
        else if ((arg == "-f" || arg == "--fft") && i + 1 < argc) {
            settings.fftSize = std::stoi(argv[++i]);
        }
        else if ((arg == "-p" || arg == "--hop") && i + 1 < argc) {
            settings.hopSize = std::stoi(argv[++i]);
        }
        else if ((arg == "-s" || arg == "--size") && i + 1 < argc) {
            int size = std::stoi(argv[++i]);
            settings.imageWidth = size;
            settings.imageHeight = size;
        }
        else if ((arg == "-r" || arg == "--samplerate") && i + 1 < argc) {
            settings.sampleRate = std::stoi(argv[++i]);
        }
        else if ((arg == "-w" || arg == "--window") && i + 1 < argc) {
            settings.windowFunction = std::stoi(argv[++i]);
        }
        else if ((arg == "-t" || arg == "--transport") && i + 1 < argc) {
            std::string mode = argv[++i];
            if (mode == "sharedmem" || mode == "0") settings.transportMode = 0;
            else if (mode == "spout" || mode == "1") settings.transportMode = 1;
            else if (mode == "both" || mode == "2") settings.transportMode = 2;
        }
        else if (arg == "--send-name" && i + 1 < argc) {
            sendName = argv[++i];
        }
        else if (arg == "--receive-name" && i + 1 < argc) {
            receiveName = argv[++i];
        }
        else if (arg == "--no-send-display") {
            settings.showSendDisplay = false;
        }
        else if (arg == "--no-receive-display") {
            settings.showReceiveDisplay = false;
        }
        else if (arg == "--no-display") {
            settings.showSendDisplay = false;
            settings.showReceiveDisplay = false;
        }
        else if ((arg == "-c" || arg == "--config") && i + 1 < argc) {
            loadConfig(argv[++i], settings);
        }
    }
    
    return true;
}

void ConfigManager::printUsage(const char* programName) {
    std::cout << "AudioVisualizerRT - Real-time Audio to Visual Converter\n\n";
    std::cout << "Usage: " << programName << " [options]\n\n";
    std::cout << "Options:\n";
    std::cout << "  -h, --help              Show this help message\n";
    std::cout << "  --list-devices          List available audio devices\n";
    std::cout << "  --list-spout            List available Spout senders\n";
    std::cout << "  --loopback              Loopback test mode (receive own send)\n";
    std::cout << "  -i, --input <id>        Input device ID (-1 for default)\n";
    std::cout << "  -o, --output <id>       Output device ID (-1 for default)\n";
    std::cout << "  -f, --fft <size>        FFT size (default: 4096)\n";
    std::cout << "  -p, --hop <size>        Hop size (default: 1024)\n";
    std::cout << "  -s, --size <pixels>     Image size (default: 256)\n";
    std::cout << "  -r, --samplerate <hz>   Sample rate (default: 44100)\n";
    std::cout << "  -w, --window <type>     Window function: 0=Hann, 1=Hamming, 2=Blackman, 3=Kaiser\n";
    std::cout << "  -t, --transport <mode>  Transport: sharedmem, spout, or both (default: both)\n";
    std::cout << "  --send-name <name>      Sender name (default: AudioVisualizerRT)\n";
    std::cout << "  --receive-name <name>   Receiver name (default: AudioVisualizerRT_Return)\n";
    std::cout << "  --no-send-display       Disable send display\n";
    std::cout << "  --no-receive-display    Disable receive display\n";
    std::cout << "  --no-display            Disable all displays\n";
    std::cout << "  -c, --config <file>     Load configuration from file\n";
    std::cout << "\nExample:\n";
    std::cout << "  " << programName << " -i 0 -o 1 -f 4096 -p 512 -s 256 -t spout\n";
    std::cout << "\nLoopback test (audio -> visual -> audio using Spout):\n";
    std::cout << "  " << programName << " -i 0 -o 1 -t spout --loopback\n";
}

void ConfigManager::printDevices() {
    AudioEngine engine;
    
    std::cout << "\nInput Devices:\n";
    std::cout << "-------------\n";
    auto inputs = engine.getInputDevices();
    for (const auto& dev : inputs) {
        std::cout << "  [" << dev.id << "] " << dev.name;
        if (dev.isDefault) std::cout << " (default)";
        std::cout << " - " << dev.maxInputChannels << "ch @ " << dev.defaultSampleRate << "Hz\n";
    }
    
    std::cout << "\nOutput Devices:\n";
    std::cout << "--------------\n";
    auto outputs = engine.getOutputDevices();
    for (const auto& dev : outputs) {
        std::cout << "  [" << dev.id << "] " << dev.name;
        if (dev.isDefault) std::cout << " (default)";
        std::cout << " - " << dev.maxOutputChannels << "ch @ " << dev.defaultSampleRate << "Hz\n";
    }
}

void ConfigManager::printSpoutSenders() {
    std::cout << "\nAvailable Spout Senders:\n";
    std::cout << "------------------------\n";
    auto senders = SpoutTransport::listSenders();
    if (senders.empty()) {
        std::cout << "  (no active Spout senders found)\n";
    } else {
        for (const auto& name : senders) {
            std::cout << "  - " << name << "\n";
        }
    }
}

} // namespace avrt
