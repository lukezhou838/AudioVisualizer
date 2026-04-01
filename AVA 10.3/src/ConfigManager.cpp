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
    
    file << "# AVA 10.3 Configuration\n";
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
    sendName = "AVA 10.3";
    receiveName = "AVA 10.3_Return";
    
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
            settings.bypassSpout = true;
        }
        else if (arg == "--bypass-spout") {
            // Bypass TD: Spout sender -> Spout receiver directly
            settings.bypassSpout = true;
        }
        else if (arg == "--bypass-all") {
            // Bypass everything: encode -> decode directly (no Spout transport)
            settings.bypassAll = true;
        }
        else if (arg == "--codec-test" || arg == "--bypass-transport") {
            // Bypass transport, but encode and decode via HSV natively
            settings.codecTest = true;
        }
        else if (arg == "--signal-passthrough") {
            // Input → output directly, no FFT/encode/decode/Spout
            settings.signalPassthrough = true;
            // If no audio file specified, imply test signal mode
            // (resolved after all args parsed)
        }
        else if ((arg == "-i" || arg == "--input") && i + 1 < argc) {
            inputDevice = std::stoi(argv[++i]);
        }
        else if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
            outputDevice = std::stoi(argv[++i]);
        }
        else if ((arg == "-f" || arg == "--fft" || arg == "--fft-size") && i + 1 < argc) {
            int size = std::stoi(argv[++i]);
            if (!ProcessingSettings::isValidFFTSize(size)) {
                std::cerr << "Error: Invalid FFT size " << size << ". Must be power of 2 in range 1024-16384.\n";
                std::cerr << "Valid sizes: 1024, 2048, 4096, 8192, 16384\n";
                return false;
            }
            settings.fftSize = size;
        }
        else if ((arg == "-p" || arg == "--hop" || arg == "--hop-size") && i + 1 < argc) {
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
        // Testing infrastructure options
        else if ((arg == "-d" || arg == "--duration") && i + 1 < argc) {
            settings.testDuration = std::stof(argv[++i]);
        }
        else if ((arg == "-l" || arg == "--log") && i + 1 < argc) {
            settings.logFile = argv[++i];
        }
        else if (arg == "--record" && i + 1 < argc) {
            settings.recordFile = argv[++i];
        }
        else if (arg == "--json") {
            settings.jsonOutput = true;
        }
        else if (arg == "--headless") {
            settings.headless = true;
            settings.showSendDisplay = false;
            settings.showReceiveDisplay = false;
        }
        // Test suite and benchmark options
        else if (arg == "-T" || arg == "--test") {
            settings.runTestSuite = true;
        }
        else if (arg == "-B" || arg == "--benchmark") {
            settings.runBenchmark = true;
        }
        else if (arg == "-S" || arg == "--stress") {
            settings.runStressTest = true;
        }
        else if (arg == "-L" || arg == "--live") {
            settings.runLiveTest = true;
        }
        else if (arg == "--stress-duration" && i + 1 < argc) {
            settings.stressTestDuration = std::stoi(argv[++i]);
        }
        else if (arg == "--live-duration" && i + 1 < argc) {
            settings.liveTestDuration = std::stoi(argv[++i]);
        }
        else if (arg == "--no-phase-vocoder") {
            settings.usePhaseVocoder = false;
        }
        else if (arg == "--no-multires") {
            settings.useMultiResolution = false;
        }
        else if ((arg == "--bins" || arg == "--bins-per-row") && i + 1 < argc) {
            int bins = std::stoi(argv[++i]);
            // Validate power of 2 between 1 and 128
            if (bins > 0 && (bins & (bins - 1)) == 0 && bins <= 128) {
                settings.initialBinsPerRow = bins;
            } else {
                std::cerr << "Error: bins-per-row must be power of 2 (1,2,4,8,16,32,64,128)\n";
                return false;
            }
        }
        else if (arg == "--iterations" && i + 1 < argc) {
            settings.benchmarkIterations = std::stoi(argv[++i]);
        }
        else if (arg == "--test-output" && i + 1 < argc) {
            settings.testOutputPath = argv[++i];
        }
        // Audio file playback
        else if (arg == "--audio-file" && i + 1 < argc) {
            settings.audioFilePath = argv[++i];
            settings.useAudioFile = true;
        }
        else if (arg == "--audio-file-loop") {
            settings.audioFileLoop = true;
        }
        // Test signal injection options
        else if (arg == "--test-signal" && i + 1 < argc) {
            settings.useTestSignal = true;
            std::string sigType = argv[++i];
            if (sigType == "silence") settings.testSignalType = TestSignalType::Silence;
            else if (sigType == "sweep" || sigType == "sine-sweep") settings.testSignalType = TestSignalType::SineSweep;
            else if (sigType == "impulse") settings.testSignalType = TestSignalType::Impulse;
            else if (sigType == "pink" || sigType == "pink-noise") settings.testSignalType = TestSignalType::PinkNoise;
            else if (sigType == "white" || sigType == "white-noise") settings.testSignalType = TestSignalType::WhiteNoise;
            else if (sigType == "sine" || sigType == "sine440") settings.testSignalType = TestSignalType::SineWave440;
            else if (sigType == "square") settings.testSignalType = TestSignalType::SquareWave440;
            else if (sigType == "multi" || sigType == "multitone") settings.testSignalType = TestSignalType::MultiTone;
            else if (sigType == "transient" || sigType == "clicks") settings.testSignalType = TestSignalType::Transient;
            else if (sigType == "stereo") settings.testSignalType = TestSignalType::StereoTest;
            else {
                std::cerr << "Error: Unknown test signal type: " << sigType << "\n";
                std::cerr << "Valid types: silence, sweep, impulse, pink, white, sine, square, multi, transient, stereo\n";
                return false;
            }
        }
        else if (arg == "--test-signal-amp" && i + 1 < argc) {
            settings.testSignalAmplitude = std::stof(argv[++i]);
        }
        // Spectral data logging
        else if (arg == "--spectral-log" && i + 1 < argc) {
            settings.spectralLogFile = argv[++i];
            settings.logSpectralData = true;
        }
        // Log all bins (vs sampling every 16th)
        else if (arg == "--log-all-bins") {
            settings.logAllBins = true;
        }
        // Sample-level audio logging
        else if (arg == "--sample-log" && i + 1 < argc) {
            settings.sampleLogFile = argv[++i];
            settings.logSampleData = true;
        }
        // Live test options
        else if (arg == "--record-input" && i + 1 < argc) {
            settings.recordInputFile = argv[++i];
        }
        else if (arg == "--test-freq" && i + 1 < argc) {
            settings.testFrequency = std::stof(argv[++i]);
        }
    }
    
    // Auto-derive record filename from audio file path when in passthrough mode.
    // Replaces "_original" with "_output" in the filename.
    if (settings.signalPassthrough && settings.useAudioFile &&
        !settings.audioFilePath.empty() && settings.recordFile.empty()) {
        // Extract directory and filename from audioFilePath
        std::string srcPath = settings.audioFilePath;
        std::string dir, base;
        auto lastSlash = srcPath.find_last_of("/\\");
        if (lastSlash != std::string::npos) {
            dir = srcPath.substr(0, lastSlash + 1);
            base = srcPath.substr(lastSlash + 1);
        } else {
            base = srcPath;
        }
        // Replace "_original" with "_output" in the filename
        auto pos = base.find("_original");
        if (pos != std::string::npos) {
            base.replace(pos, 9, "_output");
        } else {
            // If no "_original" suffix, insert "_output" before extension
            auto dot = base.find_last_of('.');
            if (dot != std::string::npos) {
                base = base.substr(0, dot) + "_output" + base.substr(dot);
            } else {
                base += "_output.wav";
            }
        }
        settings.recordFile = dir + base;
        std::cout << "[Passthrough] Auto-recording to: " << settings.recordFile << "\n";
    }

    // If hop size wasn't explicitly set, default to fftSize/4 for optimal overlap
    // Check if it's still the default value and fftSize was changed
    if (settings.hopSize == 1024 && settings.fftSize != 4096) {
        settings.hopSize = settings.fftSize / 4;
    }
    
    // Validate hop size is not larger than FFT size
    if (settings.hopSize > settings.fftSize) {
        std::cerr << "Warning: hopSize (" << settings.hopSize << ") > fftSize (" 
                  << settings.fftSize << "). Adjusting to fftSize/4.\n";
        settings.hopSize = settings.fftSize / 4;
    }
    
    return true;
}

void ConfigManager::printUsage(const char* programName) {
    std::cout << "AVA 10.3 - Real-time Audio to Visual Converter\n\n";
    std::cout << "Usage: " << programName << " [options]\n\n";
    std::cout << "Options:\n";
    std::cout << "  -h, --help              Show this help message\n";
    std::cout << "  --list-devices          List available audio devices\n";
    std::cout << "  --list-spout            List available Spout senders\n";
    std::cout << "  --loopback              Loopback test mode (receive own send)\n";
    std::cout << "  --bypass-spout          Bypass TD: Spout sender -> receiver directly\n";
    std::cout << "  --bypass-all            Bypass all: encode -> decode (no Spout)\n";
    std::cout << "  -i, --input <id>        Input device ID (-1 for default)\n";
    std::cout << "  -o, --output <id>       Output device ID (-1 for default)\n";
    std::cout << "\nFFT Configuration:\n";
    std::cout << "  -f, --fft-size <N>      FFT size: 1024, 2048, 4096, 8192, 16384 (default: 4096)\n";
    std::cout << "                          Smaller = faster response, less frequency detail\n";
    std::cout << "                          Larger  = more frequency detail, higher latency\n";
    std::cout << "  -p, --hop-size <N>      Hop size (default: fftSize/4 for 75%% overlap)\n";
    std::cout << "                          Controls frame rate: fps = sampleRate / hopSize\n";
    std::cout << "  -s, --size <pixels>     Image size (default: 256)\n";
    std::cout << "  -r, --samplerate <hz>   Sample rate (default: 48000)\n";
    std::cout << "  -w, --window <type>     Window function: 0=Hann, 1=Hamming, 2=Blackman, 3=Kaiser\n";
    std::cout << "\nProcessing Options:\n";
    std::cout << "  --no-phase-vocoder      Disable phase vocoder (may help with ring modulation)\n";
    std::cout << "  --no-multires           Disable multi-resolution FFT\n";
    std::cout << "\nTransport Options:\n";
    std::cout << "  -t, --transport <mode>  Transport: sharedmem, spout, or both (default: both)\n";
    std::cout << "  --send-name <name>      Sender name (default: AVA 10.3)\n";
    std::cout << "  --receive-name <name>   Receiver name (default: AVA 10.3_Return)\n";
    std::cout << "  --no-send-display       Disable send display\n";
    std::cout << "  --no-receive-display    Disable receive display\n";
    std::cout << "  --no-display            Disable all displays\n";
    std::cout << "  -c, --config <file>     Load configuration from file\n";
    std::cout << "\nTesting Options:\n";
    std::cout << "  -d, --duration <secs>   Run for specified seconds, then exit\n";
    std::cout << "  -l, --log <file.csv>    Log metrics to CSV file\n";
    std::cout << "  --record <file.wav>     Record output audio to WAV file\n";
    std::cout << "  --record-input <file>   Record input audio separately (for comparison)\n";
    std::cout << "  --test-freq <Hz>        Frequency for sine test signals (default: 440)\n";
    std::cout << "  --json                  Output metrics as JSON on exit\n";
    std::cout << "  --headless              Run without GUI (for automated testing)\n";
    std::cout << "  -T, --test              Run automated test suite\n";
    std::cout << "  -B, --benchmark         Run performance benchmark\n";
    std::cout << "  -S, --stress            Run real-time stress test with MultiResFFT\n";
    std::cout << "  -L, --live              Run live test across multiple settings\n";
    std::cout << "  --stress-duration <N>   Stress test duration in seconds (default: 30)\n";
    std::cout << "  --live-duration <N>     Live test duration per config in seconds (default: 10)\n";
    std::cout << "  --iterations <N>        Benchmark iterations (default: 100)\n";
    std::cout << "  --test-output <path>    Test output directory (default: ./test_output)\n";
    std::cout << "\nFFT Size Trade-offs (at 48kHz):\n";
    std::cout << "  1024:  ~21ms latency, 46.9 Hz/bin, 188 fps (for transients/percussion)\n";
    std::cout << "  2048:  ~43ms latency, 23.4 Hz/bin,  94 fps (fast response)\n";
    std::cout << "  4096:  ~85ms latency, 11.7 Hz/bin,  47 fps (balanced - RECOMMENDED)\n";
    std::cout << "  8192: ~170ms latency,  5.9 Hz/bin,  23 fps (tonal analysis)\n";
    std::cout << " 16384: ~341ms latency,  2.9 Hz/bin,  12 fps (precise pitch detection)\n";
    std::cout << "\nExample:\n";
    std::cout << "  " << programName << " -i 0 -o 1 --fft-size 4096 --hop-size 1024 -t spout\n";
    std::cout << "  " << programName << " --fft-size 8192  # High frequency resolution\n";
    std::cout << "  " << programName << " --fft-size 1024  # Low latency mode\n";
    std::cout << "\nBypass Test Modes (staged pipeline testing):\n";
    std::cout << "  Signal passthrough (bypass everything, test signal gen only):\n";
    std::cout << "    " << programName << " --signal-passthrough --test-signal sine --record siggen.wav\n";
    std::cout << "  Internal loopback (bypass TD and Spout, test analysis+synthesis):\n";
    std::cout << "    " << programName << " --bypass-all\n";
    std::cout << "  Spout loopback (bypass TD, test Spout transport):\n";
    std::cout << "    " << programName << " --bypass-spout\n";
    std::cout << "\nDiagnostic Tests:\n";
    std::cout << "  If bypass-all sounds clean but bypass-spout has issues -> Spout is the problem\n";
    std::cout << "  If bypass-spout is clean but TD external loop has issues -> TD is the problem\n";
    std::cout << "  If bypass-all has issues -> Internal DSP/codec is the problem\n";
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
