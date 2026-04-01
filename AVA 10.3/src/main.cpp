#include "Application.h"
#include "ConfigManager.h"
#include "SpectralProcessor.h"
#include "MultiResolutionFFT.h"
#include "testing/TestRunner.h"
#include <iostream>
#include <iomanip>
#include <csignal>
#include <chrono>
#include <thread>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <Windows.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Global application pointer for signal handling
static avrt::Application* g_app = nullptr;

void signalHandler(int signal) {
    std::cout << "\nReceived signal " << signal << ", stopping...\n";
    if (g_app) {
        g_app->stop();
    }
}

// Unhandled exception filter — runs on the crashing thread before the process
// terminates. Prints the exception code and faulting address so we can identify
// which thread and code path triggered the 0xC0000005 access violation.
static LONG WINAPI avaExceptionFilter(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    void* addr = ep->ExceptionRecord->ExceptionAddress;
    DWORD tid = GetCurrentThreadId();
    fprintf(stderr, "[AVA CRASH] Exception 0x%08lX at address %p on thread %lu\n",
            code, addr, (unsigned long)tid);
    fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH; // Let the default handler run (create dump etc.)
}

int main(int argc, char* argv[]) {
    SetUnhandledExceptionFilter(avaExceptionFilter);

    std::cout << "AVA 10.3\n";
    std::cout << "Real-time Audio to Visual Converter with CUDA FFT\n\n";
    
    // Parse command line
    avrt::ProcessingSettings settings;
    int inputDevice = -1;
    int outputDevice = -1;
    std::string sendName = "AVA 10.3";
    std::string receiveName = "AVA 10.3_Return";
    // NOTE: Spout uses sendName directly as the Windows named section.
    // SharedMemoryTransport uses a .shmem suffix to avoid colliding with Spout's
    // own DirectX texture sharing section which has the same base name.
    std::string shmemSendName    = sendName    + ".shmem";
    std::string shmemReceiveName = receiveName + ".shmem";
    
    if (!avrt::ConfigManager::parseCommandLine(argc, argv, settings, 
                                                inputDevice, outputDevice,
                                                sendName, receiveName)) {
        return 0;  // Help was printed or device list requested
    }
    
    // Handle test suite mode
    if (settings.runTestSuite) {
        std::cout << "Running automated test suite...\n";
        avrt::TestRunner runner(settings.sampleRate);
        runner.setOutputPath(settings.testOutputPath);
        runner.setSaveWavFiles(true);
        runner.setVerbose(true);
        runner.addStandardTestSuite();
        
        auto results = runner.runAllTests();
        runner.printResults(results);
        
        return results.allPassed() ? 0 : 1;
    }
    
    // Handle benchmark mode
    if (settings.runBenchmark) {
        std::cout << "Running performance benchmark (" << settings.benchmarkIterations << " iterations)...\n";
        
        avrt::SpectralProcessor proc;
        proc.initialize(settings.fftSize, settings.hopSize, settings.sampleRate, 
                        static_cast<avrt::WindowFunction>(settings.windowFunction));
        
        std::vector<float> testLeft(settings.fftSize, 0.0f);
        std::vector<float> testRight(settings.fftSize, 0.0f);
        
        // Generate test signal (1kHz sine)
        for (int i = 0; i < settings.fftSize; ++i) {
            testLeft[i] = static_cast<float>(std::sin(2.0 * M_PI * 1000.0 * i / settings.sampleRate));
            testRight[i] = testLeft[i];
        }
        
        auto start = std::chrono::high_resolution_clock::now();
        
        for (int iter = 0; iter < settings.benchmarkIterations; ++iter) {
            proc.pushSamples(testLeft.data(), testRight.data(), settings.hopSize);
            while (proc.isFrameReady()) {
                auto frame = proc.getFrame();
            }
        }
        
        auto end = std::chrono::high_resolution_clock::now();
        double totalMs = std::chrono::duration<double, std::milli>(end - start).count();
        double avgMs = totalMs / settings.benchmarkIterations;
        double fps = 1000.0 / avgMs;
        
        std::cout << "\nBenchmark Results:\n";
        std::cout << "  FFT Size: " << settings.fftSize << "\n";
        std::cout << "  Hop Size: " << settings.hopSize << "\n";
        std::cout << "  Iterations: " << settings.benchmarkIterations << "\n";
        std::cout << "  Total time: " << totalMs << " ms\n";
        std::cout << "  Average: " << avgMs << " ms/frame\n";
        std::cout << "  Max FPS: " << fps << "\n";
        
        if (settings.jsonOutput) {
            std::cout << "\n{\"benchmark\":{";
            std::cout << "\"fft_size\":" << settings.fftSize << ",";
            std::cout << "\"hop_size\":" << settings.hopSize << ",";
            std::cout << "\"iterations\":" << settings.benchmarkIterations << ",";
            std::cout << "\"total_ms\":" << totalMs << ",";
            std::cout << "\"avg_ms\":" << avgMs << ",";
            std::cout << "\"max_fps\":" << fps;
            std::cout << "}}\n";
        }
        
        return 0;
    }
    
    // Handle stress test mode - tests REAL-TIME performance with MultiResolutionFFT
    if (settings.runStressTest) {
        std::cout << "Running REAL-TIME stress test (" << settings.stressTestDuration << " seconds)...\n";
        std::cout << "This tests actual realtime performance with MultiResolutionFFT\n\n";
        
        // Create SpectralProcessor
        avrt::SpectralProcessor spectralProc;
        spectralProc.initialize(settings.fftSize, settings.hopSize, settings.sampleRate, 
                                static_cast<avrt::WindowFunction>(settings.windowFunction));
        
        // Create MultiResolutionFFT with default bands
        avrt::MultiResolutionFFT multiResFFT;
        multiResFFT.addBand(0, 500, 8192, 2048);      // Bass: high freq resolution
        multiResFFT.addBand(500, 2000, 4096, 1024);   // Mids: balanced
        multiResFFT.addBand(2000, 8000, 2048, 512);   // Highs: faster response
        multiResFFT.addBand(8000, 20000, 1024, 256);  // Air: fastest response
        multiResFFT.initialize(settings.sampleRate);
        
        // Generate synthetic audio (mix of frequencies)
        std::vector<float> testLeft(settings.hopSize);
        std::vector<float> testRight(settings.hopSize);
        
        // Performance tracking
        int totalFrames = 0;
        int droppedFrames = 0;
        double totalSpecProcMs = 0.0;
        double totalMultiResMs = 0.0;
        double maxSpecProcMs = 0.0;
        double maxMultiResMs = 0.0;
        
        float targetFrameTime = 1000.0f * settings.hopSize / settings.sampleRate;  // ms per frame
        
        std::cout << "Target frame time: " << targetFrameTime << " ms\n";
        std::cout << "Running stress test...\n\n";
        
        auto testStart = std::chrono::high_resolution_clock::now();
        auto lastReport = testStart;
        int phase = 0;
        
        while (true) {
            auto now = std::chrono::high_resolution_clock::now();
            double elapsed = std::chrono::duration<double>(now - testStart).count();
            
            if (elapsed >= settings.stressTestDuration) break;
            
            // Generate audio samples (simulate real audio callback timing)
            for (int i = 0; i < settings.hopSize; ++i) {
                float t = static_cast<float>(phase + i) / settings.sampleRate;
                // Mix of frequencies to stress all bands
                float sample = 0.2f * std::sin(2.0 * M_PI * 100.0 * t);   // Bass
                sample += 0.2f * std::sin(2.0 * M_PI * 1000.0 * t);       // Mid
                sample += 0.2f * std::sin(2.0 * M_PI * 4000.0 * t);       // High
                sample += 0.2f * std::sin(2.0 * M_PI * 10000.0 * t);      // Air
                testLeft[i] = sample;
                testRight[i] = sample * 0.9f;  // Slight stereo difference
            }
            phase += settings.hopSize;
            
            // Time SpectralProcessor
            auto specStart = std::chrono::high_resolution_clock::now();
            spectralProc.pushSamples(testLeft.data(), testRight.data(), settings.hopSize);
            if (spectralProc.isFrameReady()) {
                auto frame = spectralProc.getFrame();
            }
            auto specEnd = std::chrono::high_resolution_clock::now();
            double specMs = std::chrono::duration<double, std::milli>(specEnd - specStart).count();
            totalSpecProcMs += specMs;
            if (specMs > maxSpecProcMs) maxSpecProcMs = specMs;
            
            // Time MultiResolutionFFT
            auto mrStart = std::chrono::high_resolution_clock::now();
            multiResFFT.pushSamples(testLeft.data(), testRight.data(), settings.hopSize);
            if (multiResFFT.isFrameReady()) {
                auto mrFrame = multiResFFT.getCombinedFrame();
            }
            auto mrEnd = std::chrono::high_resolution_clock::now();
            double mrMs = std::chrono::duration<double, std::milli>(mrEnd - mrStart).count();
            totalMultiResMs += mrMs;
            if (mrMs > maxMultiResMs) maxMultiResMs = mrMs;
            
            totalFrames++;
            
            // Check if we exceeded frame budget
            double totalMs = specMs + mrMs;
            if (totalMs > targetFrameTime) {
                droppedFrames++;
            }
            
            // Progress report every 5 seconds
            auto reportElapsed = std::chrono::duration<double>(now - lastReport).count();
            if (reportElapsed >= 5.0) {
                double progress = elapsed / settings.stressTestDuration * 100.0;
                double dropRate = 100.0 * droppedFrames / totalFrames;
                std::cout << "  " << static_cast<int>(progress) << "% complete, "
                          << droppedFrames << " dropped frames (" << dropRate << "%)\n";
                lastReport = now;
            }
            
            // Sleep to simulate real-time timing (but at 10x speed for faster testing)
            std::this_thread::sleep_for(std::chrono::microseconds(static_cast<int>(targetFrameTime * 100)));
        }
        
        // Report results
        double avgSpecMs = totalSpecProcMs / totalFrames;
        double avgMultiResMs = totalMultiResMs / totalFrames;
        double dropRate = 100.0 * droppedFrames / totalFrames;
        
        std::cout << "\n================================================================\n";
        std::cout << "           STRESS TEST RESULTS\n";
        std::cout << "================================================================\n";
        std::cout << " Duration:           " << settings.stressTestDuration << " seconds\n";
        std::cout << " Total Frames:       " << totalFrames << "\n";
        std::cout << " Target Frame Time:  " << targetFrameTime << " ms\n";
        std::cout << "----------------------------------------------------------------\n";
        std::cout << " SpectralProcessor:\n";
        std::cout << "   Average:          " << avgSpecMs << " ms\n";
        std::cout << "   Max:              " << maxSpecProcMs << " ms\n";
        std::cout << "----------------------------------------------------------------\n";
        std::cout << " MultiResolutionFFT:\n";
        std::cout << "   Average:          " << avgMultiResMs << " ms\n";
        std::cout << "   Max:              " << maxMultiResMs << " ms\n";
        std::cout << "   Last GPU Sync:    " << multiResFFT.getLastProcessTimeMs() << " ms\n";
        std::cout << "----------------------------------------------------------------\n";
        std::cout << " DROPPED FRAMES:     " << droppedFrames << " (" << dropRate << "%)\n";
        std::cout << "================================================================\n";
        
        bool passed = dropRate < 5.0;  // <5% drops is acceptable
        std::cout << " STATUS: " << (passed ? "PASS" : "FAIL") << "\n";
        std::cout << "================================================================\n";
        
        if (settings.jsonOutput) {
            std::cout << "\n{\"stress_test\":{";
            std::cout << "\"duration\":" << settings.stressTestDuration << ",";
            std::cout << "\"total_frames\":" << totalFrames << ",";
            std::cout << "\"dropped_frames\":" << droppedFrames << ",";
            std::cout << "\"drop_rate\":" << dropRate << ",";
            std::cout << "\"spec_avg_ms\":" << avgSpecMs << ",";
            std::cout << "\"spec_max_ms\":" << maxSpecProcMs << ",";
            std::cout << "\"mr_avg_ms\":" << avgMultiResMs << ",";
            std::cout << "\"mr_max_ms\":" << maxMultiResMs << ",";
            std::cout << "\"passed\":" << (passed ? "true" : "false");
            std::cout << "}}\n";
        }
        
        return passed ? 0 : 1;
    }
    
    // Handle live test mode - runs actual application with REAL Spout transport
    // REQUIRES: TouchDesigner running with Spout In/Out connected
    if (settings.runLiveTest) {
        std::cout << "================================================================\n";
        std::cout << "     LIVE AUDIO QUALITY TEST - REAL SPOUT TRANSPORT\n";
        std::cout << "================================================================\n";
        std::cout << "This test uses the ACTUAL Spout pipeline through TouchDesigner.\n";
        std::cout << "Ensure TD is running with AVA 10.3 Spout In → Out connected.\n\n";
        
        // Create test output directory
        std::filesystem::create_directories(settings.testOutputPath);
        
        // Test signals to run through the live pipeline
        struct LiveTestCase {
            const char* name;
            const char* signalType;  // --test-signal parameter
            float frequency;         // For tones
            int durationSec;
            float minSNR;            // Minimum acceptable SNR (dB)
            float maxNoiseFloor;     // Maximum noise floor (dBFS)
        };
        
        std::vector<LiveTestCase> tests = {
            // Basic tones - test frequency accuracy and noise floor
            {"1kHz_Tone",      "sine",    1000.0f, settings.liveTestDuration, -5.0f, -60.0f},
            {"440Hz_Tone",     "sine",     440.0f, settings.liveTestDuration, -5.0f, -60.0f},
            {"100Hz_Bass",     "sine",     100.0f, settings.liveTestDuration, -5.0f, -60.0f},
            {"5kHz_High",      "sine",    5000.0f, settings.liveTestDuration, -5.0f, -60.0f},
            
            // Sweep - test full frequency range
            {"Sweep_20_20k",   "sweep",      0.0f, settings.liveTestDuration, -10.0f, -50.0f},
            
            // Noise - test spectral flatness
            {"Pink_Noise",     "pink",       0.0f, settings.liveTestDuration, -10.0f, -50.0f},
            {"White_Noise",    "white",      0.0f, settings.liveTestDuration, -10.0f, -50.0f},
            
            // Transients - test timing accuracy
            {"Click_Track",    "clicks",     0.0f, settings.liveTestDuration, -15.0f, -40.0f},
            
            // Multi-tone - test intermodulation
            {"Multi_Tone",     "multitone",  0.0f, settings.liveTestDuration, -10.0f, -50.0f},
            
            // Silence - measure true noise floor of pipeline
            {"Silence",        "silence",    0.0f, 5, 0.0f, -80.0f},
        };
        
        std::cout << "Running " << tests.size() << " live tests via Spout → TD → Spout...\n";
        std::cout << "Each test runs for " << settings.liveTestDuration << " seconds.\n\n";
        
        struct LiveTestResult {
            std::string name;
            bool passed;
            float snrDb;
            float noiseFloor;
            float correlation;
            int dropouts;
            std::string details;
        };
        
        std::vector<LiveTestResult> results;
        
        for (const auto& test : tests) {
            std::cout << "----------------------------------------------------------------\n";
            std::cout << "Testing: " << test.name << "\n";
            
            std::string origFile = settings.testOutputPath + "/" + test.name + "_original.wav";
            std::string procFile = settings.testOutputPath + "/" + test.name + "_processed.wav";
            
            // Build command - NO --bypass-all, uses real Spout transport
            std::string cmd = "\"" + std::string(argv[0]) + "\"";
            cmd += " --headless";
            cmd += " --duration " + std::to_string(test.durationSec);
            cmd += " --test-signal " + std::string(test.signalType);
            if (test.frequency > 0.0f) {
                cmd += " --test-freq " + std::to_string(static_cast<int>(test.frequency));
            }
            cmd += " --record \"" + procFile + "\"";
            cmd += " --record-input \"" + origFile + "\"";
            cmd += " --json";
            // Note: NO --bypass-all - this uses real Spout transport to TD
            
            std::cout << "  Command: " << cmd << "\n";
            std::cout << "  Waiting for Spout connection to TD...\n";
            
            // Run the test
            FILE* pipe = _popen(cmd.c_str(), "r");
            if (!pipe) {
                std::cerr << "  ERROR: Failed to run subprocess\n";
                results.push_back({test.name, false, 0, 0, 0, 0, "Failed to start"});
                continue;
            }
            
            std::string output;
            char buffer[256];
            while (fgets(buffer, sizeof(buffer), pipe)) {
                output += buffer;
                std::cout << buffer;  // Show live output
            }
            
            int exitCode = _pclose(pipe);
            
            LiveTestResult result;
            result.name = test.name;
            result.passed = (exitCode == 0);
            result.snrDb = 0;
            result.noiseFloor = -200;
            result.correlation = 0;
            result.dropouts = 0;
            
            // Analyze the recorded files if they exist
            if (std::filesystem::exists(origFile) && std::filesystem::exists(procFile)) {
                std::cout << "  Analyzing recorded audio...\n";
                
                // Use AudioAnalyserCLI to compare
                std::string analyzerPath = ".\\AudioAnalyserCLI.exe";
                if (!std::filesystem::exists(analyzerPath)) {
                    analyzerPath = "..\\..\\..\\build\\Release\\AudioAnalyserCLI.exe";
                }
                
                std::string dataFile = settings.testOutputPath + "/" + test.name + "_analysis.dat";
                std::string analyzeCmd = "\"" + analyzerPath + "\" \"" + procFile + "\" -d \"" + dataFile + "\" -q";
                
                FILE* analyzePipe = _popen(analyzeCmd.c_str(), "r");
                if (analyzePipe) {
                    while (fgets(buffer, sizeof(buffer), analyzePipe)) {
                        // Parse output for metrics
                    }
                    _pclose(analyzePipe);
                    
                    // Read the data file for metrics
                    std::ifstream dataIn(dataFile);
                    if (dataIn) {
                        std::string line;
                        while (std::getline(dataIn, line)) {
                            if (line.find("snr_db=") == 0) {
                                result.snrDb = std::stof(line.substr(7));
                            } else if (line.find("noise_floor_db=") == 0) {
                                result.noiseFloor = std::stof(line.substr(15));
                            } else if (line.find("dropout_count=") == 0) {
                                result.dropouts = std::stoi(line.substr(14));
                            }
                        }
                    }
                }
                
                // Check pass/fail criteria
                result.passed = (result.snrDb >= test.minSNR) && 
                               (result.noiseFloor <= test.maxNoiseFloor) &&
                               (result.dropouts == 0);
                
                if (!result.passed) {
                    std::ostringstream ss;
                    if (result.snrDb < test.minSNR) 
                        ss << "SNR=" << result.snrDb << "<" << test.minSNR << " ";
                    if (result.noiseFloor > test.maxNoiseFloor)
                        ss << "Noise=" << result.noiseFloor << ">" << test.maxNoiseFloor << " ";
                    if (result.dropouts > 0)
                        ss << "Dropouts=" << result.dropouts;
                    result.details = ss.str();
                }
            } else {
                result.passed = false;
                result.details = "Recording files not created - Spout connection failed?";
            }
            
            results.push_back(result);
            std::cout << "  Result: " << (result.passed ? "PASS" : "FAIL");
            if (!result.details.empty()) std::cout << " - " << result.details;
            std::cout << "\n\n";
        }
        
        // Summary
        std::cout << "================================================================\n";
        std::cout << "               LIVE PIPELINE TEST SUMMARY\n";
        std::cout << "================================================================\n";
        std::cout << std::left << std::setw(20) << "Test" 
                  << std::setw(8) << "Status" 
                  << std::setw(10) << "SNR(dB)"
                  << std::setw(12) << "NoiseFloor"
                  << std::setw(10) << "Dropouts"
                  << "Details\n";
        std::cout << "----------------------------------------------------------------\n";
        
        int passCount = 0;
        for (const auto& r : results) {
            std::cout << std::left << std::setw(20) << r.name;
            std::cout << std::setw(8) << (r.passed ? "PASS" : "FAIL");
            std::cout << std::setw(10) << std::fixed << std::setprecision(1) << r.snrDb;
            std::cout << std::setw(12) << r.noiseFloor;
            std::cout << std::setw(10) << r.dropouts;
            std::cout << r.details << "\n";
            if (r.passed) passCount++;
        }
        
        std::cout << "================================================================\n";
        std::cout << "Total: " << passCount << "/" << results.size() << " passed\n";
        std::cout << "================================================================\n";
        
        if (passCount < results.size()) {
            std::cout << "\nFailed tests indicate issues in the LIVE pipeline:\n";
            std::cout << "- Dropouts: Ring buffer underruns, Spout stalls, or WASAPI issues\n";
            std::cout << "- High noise floor: Additive synthesis numerical errors\n";
            std::cout << "- Low SNR: Phase accumulator drift or frame drops\n";
        }
        
        return (passCount == results.size()) ? 0 : 1;
    }
    
    // Set up signal handler
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);
    
    // Create and run application
    avrt::Application app;
    g_app = &app;
    
    if (!app.initialize(settings, inputDevice, outputDevice, sendName, receiveName,
                         shmemSendName, shmemReceiveName)) {
        std::cerr << "Failed to initialize application" << std::endl;
        return 1;
    }
    
    app.run();
    
    g_app = nullptr;
    return 0;
}
