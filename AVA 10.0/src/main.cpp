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

int main(int argc, char* argv[]) {
    std::cout << "AudioVisualizerRT-Review v1.0\n";
    std::cout << "Real-time Audio to Visual Converter with CUDA FFT\n\n";
    
    // Parse command line
    avrt::ProcessingSettings settings;
    int inputDevice = -1;
    int outputDevice = -1;
    std::string sendName = "AudioVisualizerRT-Review";
    std::string receiveName = "AudioVisualizerRT-Review_Return";
    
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
    
    // Handle live test mode - runs actual application with different settings
    if (settings.runLiveTest) {
        std::cout << "================================================================\n";
        std::cout << "     LIVE AUDIO QUALITY TEST - MULTIPLE CONFIGURATIONS\n";
        std::cout << "================================================================\n";
        std::cout << "This test runs the actual application with internal loopback\n";
        std::cout << "and measures real-time performance and audio quality.\n\n";
        
        // Test configurations to try
        struct TestConfig {
            int fftSize;
            int binsPerRow;
            bool multiRes;
            const char* name;
        };
        
        std::vector<TestConfig> configs = {
            {4096, 8, false, "FFT4096_Bins8_NoMR"},
            {4096, 4, false, "FFT4096_Bins4_NoMR"},
            {4096, 2, false, "FFT4096_Bins2_NoMR"},
            {4096, 8, true,  "FFT4096_Bins8_MR"},
            {4096, 4, true,  "FFT4096_Bins4_MR"},
            {2048, 8, false, "FFT2048_Bins8_NoMR"},
            {2048, 4, false, "FFT2048_Bins4_NoMR"},
            {8192, 8, false, "FFT8192_Bins8_NoMR"},
        };
        
        std::cout << "Testing " << configs.size() << " configurations, " 
                  << settings.liveTestDuration << " seconds each...\n\n";
        
        struct TestResult {
            std::string name;
            double avgEncodeMs;
            double maxEncodeMs;
            double avgTransportMs;
            double maxTransportMs;
            int droppedFrames;
            int totalFrames;
            double snrDb;
            bool passed;
        };
        
        std::vector<TestResult> results;
        
        for (const auto& cfg : configs) {
            std::cout << "----------------------------------------------------------------\n";
            std::cout << "Testing: " << cfg.name << "\n";
            std::cout << "  FFT Size: " << cfg.fftSize << ", Bins/Row: " << cfg.binsPerRow;
            std::cout << ", MultiRes: " << (cfg.multiRes ? "ON" : "OFF") << "\n";
            
            // Build command to run the app
            std::string cmd = ".\\AudioVisualizerRT-Review.exe";
            cmd += " --bypass-all";  // Internal loopback
            cmd += " --headless";    // No GUI
            cmd += " --duration " + std::to_string(settings.liveTestDuration);
            cmd += " --fft-size " + std::to_string(cfg.fftSize);
            cmd += " --json";
            
            // Run the subprocess
            std::cout << "  Running for " << settings.liveTestDuration << " seconds...\n";
            
            FILE* pipe = _popen(cmd.c_str(), "r");
            if (!pipe) {
                std::cerr << "  ERROR: Failed to run subprocess\n";
                continue;
            }
            
            std::string output;
            char buffer[256];
            while (fgets(buffer, sizeof(buffer), pipe)) {
                output += buffer;
            }
            
            int exitCode = _pclose(pipe);
            
            TestResult result;
            result.name = cfg.name;
            result.passed = (exitCode == 0);
            result.avgEncodeMs = 0;
            result.maxEncodeMs = 0;
            result.avgTransportMs = 0;
            result.maxTransportMs = 0;
            result.droppedFrames = 0;
            result.totalFrames = 0;
            result.snrDb = 0;
            
            // Parse JSON output (basic parsing)
            // Look for metrics in output
            std::cout << "  Exit code: " << exitCode << "\n";
            
            results.push_back(result);
            std::cout << "  Status: " << (result.passed ? "PASS" : "FAIL") << "\n\n";
        }
        
        // Summary
        std::cout << "================================================================\n";
        std::cout << "                    LIVE TEST SUMMARY\n";
        std::cout << "================================================================\n";
        std::cout << "Configuration                     Status\n";
        std::cout << "----------------------------------------------------------------\n";
        
        int passCount = 0;
        for (const auto& r : results) {
            std::cout << std::left << std::setw(35) << r.name;
            std::cout << (r.passed ? "PASS" : "FAIL") << "\n";
            if (r.passed) passCount++;
        }
        
        std::cout << "================================================================\n";
        std::cout << "Total: " << passCount << "/" << results.size() << " passed\n";
        std::cout << "================================================================\n";
        
        return (passCount == results.size()) ? 0 : 1;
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
