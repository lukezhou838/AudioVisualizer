// Audio Visualizer - CLI Entry Point
// Command-line interface for audio-to-image and image-to-audio conversion

#define _USE_MATH_DEFINES
#include "audio_processor.h"
#include <iostream>
#include <string>
#include <cstdlib>
#include <sstream>
#include <array>
#include <memory>

// Execute a system command and return exit code
int executeCommand(const std::string& cmd) {
    return std::system(cmd.c_str());
}

// Execute command and capture output
std::string executeCommandGetOutput(const std::string& cmd) {
    std::string result;
    #ifdef _WIN32
    std::unique_ptr<FILE, decltype(&_pclose)> pipe(_popen(cmd.c_str(), "r"), _pclose);
    #else
    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd.c_str(), "r"), pclose);
    #endif
    if (!pipe) {
        return "";
    }
    std::array<char, 256> buffer;
    while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
        result += buffer.data();
    }
    return result;
}

// Video properties structure
struct VideoInfo {
    int width = 0;
    int height = 0;
    double fps = 0.0;
    double duration = 0.0;
    std::string codec;
    std::string pixelFormat;
    bool valid = false;
    std::string errorMessage;
};

// Probe video file using ffprobe
VideoInfo probeVideo(const std::string& videoPath) {
    VideoInfo info;
    
    // Build ffprobe command
    std::string cmd = "ffprobe -v error -select_streams v:0 "
                      "-show_entries stream=width,height,r_frame_rate,codec_name,pix_fmt,duration "
                      "-of csv=p=0 \"" + videoPath + "\" 2>&1";
    
    std::string output = executeCommandGetOutput(cmd);
    
    if (output.empty()) {
        info.errorMessage = "ffprobe failed or returned no output";
        return info;
    }
    
    // Check for error messages
    if (output.find("No such file") != std::string::npos || 
        output.find("Invalid") != std::string::npos ||
        output.find("Error") != std::string::npos) {
        info.errorMessage = output;
        return info;
    }
    
    // Parse CSV output: codec,width,height,pix_fmt,fps_num/fps_den,duration
    std::istringstream ss(output);
    std::string token;
    std::vector<std::string> fields;
    
    while (std::getline(ss, token, ',')) {
        // Trim whitespace
        token.erase(0, token.find_first_not_of(" \t\r\n"));
        token.erase(token.find_last_not_of(" \t\r\n") + 1);
        fields.push_back(token);
    }
    
    if (fields.size() >= 5) {
        info.codec = fields[0];
        info.width = std::stoi(fields[1]);
        info.height = std::stoi(fields[2]);
        info.pixelFormat = fields[3];
        
        // Parse frame rate (format: num/den)
        std::string fpsStr = fields[4];
        size_t slashPos = fpsStr.find('/');
        if (slashPos != std::string::npos) {
            double num = std::stod(fpsStr.substr(0, slashPos));
            double den = std::stod(fpsStr.substr(slashPos + 1));
            if (den > 0) info.fps = num / den;
        } else {
            info.fps = std::stod(fpsStr);
        }
        
        // Duration (may be N/A or missing)
        if (fields.size() >= 6 && !fields[5].empty() && fields[5] != "N/A") {
            try {
                info.duration = std::stod(fields[5]);
            } catch (...) {
                info.duration = 0;
            }
        }
        
        info.valid = true;
    } else {
        info.errorMessage = "Could not parse video info: " + output;
    }
    
    return info;
}

// Validate video and print info (with target FPS for resampling)
bool validateVideoForConversion(const VideoInfo& info, int targetSize, double targetFPS, bool willResample) {
    bool hasWarnings = false;
    bool hasCriticalIssues = false;
    
    std::cout << "\n  [Video Validation]\n";
    std::cout << "    Resolution:    " << info.width << "x" << info.height;
    
    // Check aspect ratio
    if (info.width != info.height) {
        std::cout << " [NON-SQUARE - will crop to center square]\n";
        hasWarnings = true;
    } else {
        std::cout << " [OK: Square]\n";
    }
    
    // Check FPS
    std::cout << "    Source FPS:    " << std::fixed << std::setprecision(2) << info.fps << " FPS\n";
    std::cout << "    Target FPS:    " << std::setprecision(2) << targetFPS << " FPS";
    
    if (willResample && std::abs(info.fps - targetFPS) > 0.5) {
        std::cout << " [WILL RESAMPLE]\n";
    } else if (std::abs(info.fps - targetFPS) < 0.5) {
        std::cout << " [OK: Already matches]\n";
    } else {
        std::cout << "\n";
    }
    
    // Show codec info
    std::cout << "    Codec:         " << info.codec << "\n";
    std::cout << "    Pixel Format:  " << info.pixelFormat << "\n";
    
    if (info.duration > 0) {
        std::cout << "    Duration:      " << std::setprecision(2) << info.duration << " seconds\n";
        
        // Estimate output frames and audio duration (using target FPS after resampling)
        int estimatedFrames = static_cast<int>(info.duration * targetFPS);
        double estimatedAudioDuration = info.duration;  // With resampling, audio = video duration
        std::cout << "    Est. Frames:   ~" << estimatedFrames << " (after resample)\n";
        std::cout << "    Est. Audio:    ~" << std::setprecision(2) << estimatedAudioDuration << " seconds\n";
    }
    
    return !hasCriticalIssues;
}

void printUsage(const char* programName) {
    std::cout << "\n";
    std::cout << "=============================================\n";
    std::cout << "     Audio Visualizer - CLI Tool\n";
    std::cout << "=============================================\n\n";
    std::cout << "Converts audio to 32-bit float EXR image sequence and vice versa.\n";
    std::cout << "No metadata stored - reconstruction relies on pixel positions only.\n\n";
    
    std::cout << "Usage:\n";
    std::cout << "  " << programName << " <command> [options] <input> <output>\n\n";
    
    std::cout << "Commands:\n";
    std::cout << "  audio2exr  [opts] <input.wav> <output_folder>   Convert audio to EXR\n";
    std::cout << "  exr2audio  [opts] <input_folder> <output.wav>   Convert EXR to audio\n";
    std::cout << "  video2audio [opts] <input.mp4> <output.wav>     Convert video to audio\n";
    std::cout << "  info       <input.wav | input_folder>           Show file/sequence info\n\n";
    
    std::cout << "Options (use EITHER -s OR -w/-b, not both):\n";
    std::cout << "  -s SIZE    Square image (SIZE x SIZE). Recommended for most uses.\n";
    std::cout << "  -w WIDTH   Image width in pixels (default: 1280)\n";
    std::cout << "  -b BPR     Bins per row (1,2,4,8,16,32,64,128). Default: 2\n";
    std::cout << "  -hop SIZE  Hop size: 256, 512, 1024 (default), 2048, 4096\n";
    std::cout << "             Controls FPS: 256=172fps, 512=86fps, 1024=43fps, 2048=21fps\n";
    std::cout << "  -mode MODE Phase mode for visual->audio (exr2audio, video2audio):\n";
    std::cout << "             data  = Read phase from saturation (lossless round-trip)\n";
    std::cout << "             smart = Hybrid accumulation (DEFAULT - smooth static pixels)\n";
    std::cout << "             gen   = Pure accumulation (saturation = modulation depth)\n";
    std::cout << "  -blend N   Phase blend rate for smart mode (0.01-1.0, default 0.15)\n";
    std::cout << "  -k         Keep extracted frames (video2audio only, default: delete)\n";
    std::cout << "  -noresample  Don't resample video FPS (video2audio only)\n\n";
    
    std::cout << "Square Image Presets (-s option) - LOSSLESS:\n";
    std::cout << "  -s 1024   1024x1024  BPR=2   PanRes=512  (excellent stereo)\n";
    std::cout << "  -s 512     512x512   BPR=4   PanRes=128  (very good stereo)\n";
    std::cout << "  -s 256     256x256   BPR=8   PanRes=32   (good stereo)\n";
    std::cout << "  -s 128     128x128   BPR=16  PanRes=8    (coarse stereo)\n";
    std::cout << "  -s 64       64x64    BPR=32  PanRes=2    (L/C/R only)\n\n";
    
    std::cout << "Phase Modes (for artistic/generative visuals):\n";
    std::cout << "  -mode data   Best for: audio->visual->audio round-trip (lossless)\n";
    std::cout << "  -mode smart  Best for: Mixed static+animated visuals (no buzzing)\n";
    std::cout << "  -mode gen    Best for: Pure generative visuals (smoothest)\n\n";
    
    std::cout << "Hop Size Presets (-hop option):\n";
    std::cout << "  -hop 256   172.3 FPS  Sharp transients, percussion\n";
    std::cout << "  -hop 512   86.13 FPS  High quality, good balance\n";
    std::cout << "  -hop 1024  43.07 FPS  Balanced (default, recommended)\n";
    std::cout << "  -hop 2048  21.53 FPS  Cleaner frequencies, pads/drones\n";
    std::cout << "  -hop 4096  10.77 FPS  Sharpest frequencies, ambient\n\n";
    
    std::cout << "Examples:\n";
    std::cout << "  " << programName << " audio2exr -s 512 music.wav ./frames/\n";
    std::cout << "  " << programName << " exr2audio -s 512 -mode data ./frames/ output.wav\n";
    std::cout << "  " << programName << " video2audio -s 512 -mode smart video.mp4 output.wav\n";
    std::cout << "  " << programName << " video2audio -s 512 -mode gen -hop 512 art.mp4 output.wav\n\n";
    
    std::cout << "Fixed Conventions:\n";
    std::cout << "  FFT Size:     " << AudioVisualProcessor::DEFAULT_FFT_SIZE << " (2048 freq bins)\n";
    std::cout << "  Sample Rate:  " << AudioVisualProcessor::DEFAULT_SAMPLE_RATE << " Hz\n\n";
    
    std::cout << "Note: video2audio requires ffmpeg to be installed and in PATH.\n";
    std::cout << "      Videos are automatically resampled to target FPS for 1:1 timing.\n\n";
}

void showAudioInfo(const AudioData& audio, const std::string& filename) {
    std::cout << "\n[Audio File Information]\n";
    std::cout << "  File: " << filename << "\n";
    std::cout << "  Sample Rate: " << audio.sampleRate << " Hz\n";
    std::cout << "  Duration: " << std::fixed << std::setprecision(2) << audio.duration << " seconds\n";
    std::cout << "  Total Samples: " << audio.totalSamples << "\n";
    std::cout << "  Channels: " << audio.numChannels << "\n";
    std::cout << "  Bit Depth: " << audio.bitsPerSample << " bits\n";
}

void showFolderInfo(const std::string& folder) {
    std::cout << "\n[EXR Sequence Information]\n";
    std::cout << "  Folder: " << folder << "\n";
    
    // Count EXR files
    size_t count = 0;
    for (const auto& entry : fs::directory_iterator(folder)) {
        if (entry.path().extension() == ".exr") {
            count++;
        }
    }
    std::cout << "  EXR Files: " << count << "\n";
    
    // Read first frame to show dimensions
    try {
        std::vector<std::string> files;
        for (const auto& entry : fs::directory_iterator(folder)) {
            if (entry.path().extension() == ".exr") {
                files.push_back(entry.path().string());
            }
        }
        
        if (!files.empty()) {
            std::sort(files.begin(), files.end());
            exr::Image firstFrame = exr::readEXR(files[0]);
            
            std::cout << "  Image Size: " << firstFrame.width << " x " << firstFrame.height << " pixels\n";
            std::cout << "\n  Fixed Conventions (used for reconstruction):\n";
            std::cout << "    FFT Size:    " << AudioVisualProcessor::DEFAULT_FFT_SIZE << "\n";
            std::cout << "    Hop Size:    " << AudioVisualProcessor::DEFAULT_HOP_SIZE << "\n";
            std::cout << "    Sample Rate: " << AudioVisualProcessor::DEFAULT_SAMPLE_RATE << " Hz\n";
            std::cout << "    (Bins/Row must match what was used during conversion)\n";
            
            // Estimate audio duration
            double hopDuration = static_cast<double>(AudioVisualProcessor::DEFAULT_HOP_SIZE) 
                               / AudioVisualProcessor::DEFAULT_SAMPLE_RATE;
            double estDuration = count * hopDuration;
            std::cout << "  Est. Duration: " << std::fixed << std::setprecision(2) 
                      << estDuration << " seconds\n";
        }
    }
    catch (const std::exception& e) {
        std::cout << "  (Could not read frames: " << e.what() << ")\n";
    }
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printUsage(argv[0]);
        return 1;
    }
    
    std::string command = argv[1];
    
    // Parse options
    int squareSize = 0;  // 0 means not using square mode
    int imageWidth = AudioVisualProcessor::DEFAULT_IMAGE_WIDTH;
    int binsPerRow = AudioVisualProcessor::DEFAULT_BINS_PER_ROW;
    int hopSize = AudioVisualProcessor::DEFAULT_HOP_SIZE;
    bool keepFrames = false;
    bool resampleFPS = true;  // Default: resample to target FPS
    PhaseMode phaseMode = PhaseMode::SMART;  // Default: smart mode for smooth static pixels
    float phaseBlendRate = 0.15f;  // Default blend rate
    int argOffset = 0;
    
    // Parse all options
    int i = 2;
    while (i < argc - 2) {  // Leave room for input and output
        std::string arg = argv[i];
        if (arg == "-s" && i + 1 < argc) {
            squareSize = std::stoi(argv[i + 1]);
            argOffset += 2;
            i += 2;
        } else if (arg == "-w" && i + 1 < argc) {
            imageWidth = std::stoi(argv[i + 1]);
            argOffset += 2;
            i += 2;
        } else if (arg == "-b" && i + 1 < argc) {
            binsPerRow = std::stoi(argv[i + 1]);
            argOffset += 2;
            i += 2;
        } else if (arg == "-hop" && i + 1 < argc) {
            hopSize = std::stoi(argv[i + 1]);
            // Validate hop size
            if (hopSize != 256 && hopSize != 512 && hopSize != 1024 && hopSize != 2048 && hopSize != 4096) {
                std::cerr << "Error: Invalid hop size. Must be 256, 512, 1024, 2048, or 4096\n";
                return 1;
            }
            argOffset += 2;
            i += 2;
        } else if (arg == "-mode" && i + 1 < argc) {
            std::string modeStr = argv[i + 1];
            if (modeStr == "data") {
                phaseMode = PhaseMode::DATA;
            } else if (modeStr == "smart") {
                phaseMode = PhaseMode::SMART;
            } else if (modeStr == "gen") {
                phaseMode = PhaseMode::GEN;
            } else {
                std::cerr << "Error: Invalid phase mode. Must be 'data', 'smart', or 'gen'\n";
                return 1;
            }
            argOffset += 2;
            i += 2;
        } else if (arg == "-blend" && i + 1 < argc) {
            phaseBlendRate = std::stof(argv[i + 1]);
            if (phaseBlendRate < 0.01f || phaseBlendRate > 1.0f) {
                std::cerr << "Error: Blend rate must be between 0.01 and 1.0\n";
                return 1;
            }
            argOffset += 2;
            i += 2;
        } else if (arg == "-k") {
            keepFrames = true;
            argOffset += 1;
            i += 1;
        } else if (arg == "-noresample") {
            resampleFPS = false;
            argOffset += 1;
            i += 1;
        } else {
            break;
        }
    }
    
    // Calculate target FPS based on hop size
    double targetFPS = static_cast<double>(AudioVisualProcessor::DEFAULT_SAMPLE_RATE) / hopSize;
    
    // Helper to create processor with phase mode settings
    auto createProcessor = [&]() -> AudioVisualProcessor {
        AudioVisualProcessor proc = squareSize > 0 
            ? AudioVisualProcessor::createSquare(squareSize, AudioVisualProcessor::DEFAULT_FFT_SIZE, hopSize)
            : AudioVisualProcessor(AudioVisualProcessor::DEFAULT_FFT_SIZE, hopSize, imageWidth, binsPerRow);
        proc.setPhaseMode(phaseMode);
        proc.setPhaseBlendRate(phaseBlendRate);
        return proc;
    };
    
    if (command == "audio2exr") {
        if (argc < 4 + argOffset) {
            std::cerr << "Error: audio2exr requires input file and output folder\n";
            printUsage(argv[0]);
            return 1;
        }
        
        std::string inputFile = argv[2 + argOffset];
        std::string outputDir = argv[3 + argOffset];
        
        std::cout << "\n[Audio to EXR Conversion]\n";
        std::cout << "  Input: " << inputFile << "\n";
        std::cout << "  Output: " << outputDir << "\n";
        
        try {
            std::cout << "  Loading audio file...\n";
            AudioData audio = WavReader::readFile(inputFile);
            showAudioInfo(audio, inputFile);
            
            std::cout << "\n  Converting to EXR image sequence...\n";
            AudioVisualProcessor processor = createProcessor();
            size_t numFrames = processor.audioToImageSequence(audio, outputDir);
            
            std::cout << "  Generated " << numFrames << " EXR frames\n";
            std::cout << "  Image size: " << processor.getImageWidth() << " x " << processor.getImageHeight() << "\n";
            std::cout << "  Bins/Row: " << processor.getBinsPerRow() << "\n";
            std::cout << "  Pan resolution: " << processor.getSectionWidth() << " positions\n";
            std::cout << "\n  SUCCESS: Saved to " << outputDir << "\n\n";
            return 0;
        }
        catch (const std::exception& e) {
            std::cerr << "  ERROR: " << e.what() << "\n";
            return 1;
        }
    }
    else if (command == "exr2audio") {
        if (argc < 4 + argOffset) {
            std::cerr << "Error: exr2audio requires input folder and output file\n";
            printUsage(argv[0]);
            return 1;
        }
        
        std::string inputDir = argv[2 + argOffset];
        std::string outputFile = argv[3 + argOffset];
        
        std::cout << "\n[EXR to Audio Conversion]\n";
        std::cout << "  Input: " << inputDir << "\n";
        std::cout << "  Output: " << outputFile << "\n";
        
        try {
            showFolderInfo(inputDir);
            
            std::cout << "\n  Converting EXR sequence to audio...\n";
            AudioVisualProcessor processor = createProcessor();
            std::cout << "  Using: " << processor.getImageWidth() << "x" << processor.getImageHeight() 
                      << " (BPR=" << processor.getBinsPerRow() << ")\n";
            std::cout << "  Phase mode: " << AudioVisualProcessor::phaseModeName(processor.getPhaseMode());
            if (processor.getPhaseMode() == PhaseMode::SMART) {
                std::cout << " (blend=" << processor.getPhaseBlendRate() << ")";
            }
            std::cout << "\n";
            
            AudioData audio = processor.imageSequenceToAudio(inputDir);
            
            std::cout << "  Reconstructed audio:\n";
            std::cout << "    Duration: " << std::fixed << std::setprecision(2) << audio.duration << " seconds\n";
            std::cout << "    Samples: " << audio.totalSamples << "\n";
            
            std::cout << "\n  Saving audio file...\n";
            if (WavReader::writeFile(outputFile, audio)) {
                std::cout << "  SUCCESS: Saved to " << outputFile << "\n\n";
                return 0;
            } else {
                std::cerr << "  ERROR: Failed to save WAV file\n";
                return 1;
            }
        }
        catch (const std::exception& e) {
            std::cerr << "  ERROR: " << e.what() << "\n";
            return 1;
        }
    }
    else if (command == "video2audio") {
        if (argc < 4 + argOffset) {
            std::cerr << "Error: video2audio requires input video and output audio file\n";
            printUsage(argv[0]);
            return 1;
        }
        
        std::string inputVideo = argv[2 + argOffset];
        std::string outputFile = argv[3 + argOffset];
        
        std::cout << "\n[Video to Audio Conversion]\n";
        std::cout << "  Input: " << inputVideo << "\n";
        std::cout << "  Output: " << outputFile << "\n";
        
        try {
            // Probe video first to validate and show info
            VideoInfo videoInfo = probeVideo(inputVideo);
            
            if (!videoInfo.valid) {
                std::cerr << "  ERROR: Could not probe video file\n";
                if (!videoInfo.errorMessage.empty()) {
                    std::cerr << "  " << videoInfo.errorMessage << "\n";
                }
                return 1;
            }
            
            // Validate and show info
            if (!validateVideoForConversion(videoInfo, squareSize, targetFPS, resampleFPS)) {
                std::cerr << "  ERROR: Video has critical issues that prevent conversion\n";
                return 1;
            }
            
            // Create temp directory for frames next to output file
            fs::path outputPath(outputFile);
            fs::path tempDir = outputPath.parent_path() / (outputPath.stem().string() + "_frames_temp");
            
            std::cout << "\n  Temp frames: " << tempDir.string() << "\n";
            fs::create_directories(tempDir);
            
            // Build ffmpeg filter for cropping non-square videos to center square
            int cropSize = std::min(videoInfo.width, videoInfo.height);
            std::string cropFilter = "";
            if (videoInfo.width != videoInfo.height) {
                // Crop to center square
                cropFilter = "crop=" + std::to_string(cropSize) + ":" + std::to_string(cropSize);
            }
            
            // Build FPS filter for resampling
            std::string fpsFilter = "";
            if (resampleFPS && std::abs(videoInfo.fps - targetFPS) > 0.5) {
                // Use exact fraction for precise FPS
                fpsFilter = "fps=" + std::to_string(AudioVisualProcessor::DEFAULT_SAMPLE_RATE) + "/" + std::to_string(hopSize);
            }
            
            // Combine filters
            std::string filterChain = "";
            if (!cropFilter.empty() && !fpsFilter.empty()) {
                filterChain = " -vf \"" + cropFilter + "," + fpsFilter + "\"";
            } else if (!cropFilter.empty()) {
                filterChain = " -vf \"" + cropFilter + "\"";
            } else if (!fpsFilter.empty()) {
                filterChain = " -vf \"" + fpsFilter + "\"";
            }
            
            // Extract frames using ffmpeg
            std::cout << "  Extracting frames from video (using ffmpeg)...\n";
            if (!cropFilter.empty()) {
                std::cout << "    Cropping to " << cropSize << "x" << cropSize << " center square\n";
            }
            if (!fpsFilter.empty()) {
                std::cout << "    Resampling from " << std::fixed << std::setprecision(2) << videoInfo.fps 
                          << " FPS to " << targetFPS << " FPS\n";
            }
            
            std::string ffmpegCmd = "ffmpeg -y -i \"" + inputVideo + "\"" + filterChain 
                                  + " -pix_fmt rgb48le \"" + tempDir.string() + "/frame_%06d.exr\" 2>&1";
            
            // On Windows, redirect to NUL to suppress ffmpeg output unless there's an error
            #ifdef _WIN32
            ffmpegCmd = "ffmpeg -y -i \"" + inputVideo + "\"" + filterChain 
                      + " -pix_fmt rgb48le \"" + tempDir.string() + "\\frame_%06d.exr\" >NUL 2>&1";
            #endif
            
            int ffmpegResult = executeCommand(ffmpegCmd);
            if (ffmpegResult != 0) {
                // Try again with verbose output to show error
                std::cerr << "  ffmpeg extraction failed. Running with verbose output:\n";
                ffmpegCmd = "ffmpeg -y -i \"" + inputVideo + "\"" + filterChain 
                          + " -pix_fmt rgb48le \"" + tempDir.string() + "/frame_%06d.exr\"";
                #ifdef _WIN32
                ffmpegCmd = "ffmpeg -y -i \"" + inputVideo + "\"" + filterChain 
                          + " -pix_fmt rgb48le \"" + tempDir.string() + "\\frame_%06d.exr\"";
                #endif
                executeCommand(ffmpegCmd);
                
                // Clean up temp dir
                if (!keepFrames) {
                    fs::remove_all(tempDir);
                }
                return 1;
            }
            
            // Count extracted frames
            size_t frameCount = 0;
            int detectedWidth = 0, detectedHeight = 0;
            for (const auto& entry : fs::directory_iterator(tempDir)) {
                if (entry.path().extension() == ".exr") {
                    frameCount++;
                    if (detectedWidth == 0) {
                        // Read first frame to get dimensions
                        exr::Image firstFrame = exr::readEXR(entry.path().string());
                        detectedWidth = firstFrame.width;
                        detectedHeight = firstFrame.height;
                    }
                }
            }
            
            std::cout << "  Extracted " << frameCount << " frames (" << detectedWidth << "x" << detectedHeight << ")\n";
            
            if (frameCount == 0) {
                std::cerr << "  ERROR: No frames extracted from video\n";
                if (!keepFrames) {
                    fs::remove_all(tempDir);
                }
                return 1;
            }
            
            // Auto-detect square size if not specified
            if (squareSize == 0 && detectedWidth == detectedHeight) {
                squareSize = detectedWidth;
                std::cout << "  Auto-detected square size: " << squareSize << "\n";
            }
            
            // Convert frames to audio
            std::cout << "\n  Converting frames to audio...\n";
            AudioVisualProcessor processor = createProcessor();
            std::cout << "  Using: " << processor.getImageWidth() << "x" << processor.getImageHeight() 
                      << " (BPR=" << processor.getBinsPerRow() << ")\n";
            std::cout << "  Phase mode: " << AudioVisualProcessor::phaseModeName(processor.getPhaseMode());
            if (processor.getPhaseMode() == PhaseMode::SMART) {
                std::cout << " (blend=" << processor.getPhaseBlendRate() << ")";
            }
            std::cout << "\n";
            
            AudioData audio = processor.imageSequenceToAudio(tempDir.string());
            
            std::cout << "  Reconstructed audio:\n";
            std::cout << "    Duration: " << std::fixed << std::setprecision(2) << audio.duration << " seconds\n";
            std::cout << "    Samples: " << audio.totalSamples << "\n";
            
            std::cout << "\n  Saving audio file...\n";
            if (!WavReader::writeFile(outputFile, audio)) {
                std::cerr << "  ERROR: Failed to save WAV file\n";
                if (!keepFrames) {
                    fs::remove_all(tempDir);
                }
                return 1;
            }
            
            // Clean up temp frames unless -k specified
            if (keepFrames) {
                std::cout << "  Keeping extracted frames in: " << tempDir.string() << "\n";
            } else {
                std::cout << "  Cleaning up temporary frames...\n";
                fs::remove_all(tempDir);
            }
            
            std::cout << "  SUCCESS: Saved to " << outputFile << "\n\n";
            return 0;
        }
        catch (const std::exception& e) {
            std::cerr << "  ERROR: " << e.what() << "\n";
            return 1;
        }
    }
    else if (command == "info") {
        if (argc < 3) {
            std::cerr << "Error: info requires an input file or folder\n";
            printUsage(argv[0]);
            return 1;
        }
        
        std::string input = argv[2];
        
        try {
            fs::path path(input);
            
            if (fs::is_directory(path)) {
                showFolderInfo(input);
            }
            else if (path.extension() == ".wav" || path.extension() == ".WAV") {
                AudioData audio = WavReader::readFile(input);
                showAudioInfo(audio, input);
            }
            else {
                std::cerr << "Error: Unsupported input type\n";
                return 1;
            }
            
            std::cout << "\n";
            return 0;
        }
        catch (const std::exception& e) {
            std::cerr << "ERROR: " << e.what() << "\n";
            return 1;
        }
    }
    else if (command == "-h" || command == "--help" || command == "help") {
        printUsage(argv[0]);
        return 0;
    }
    else {
        std::cerr << "Error: Unknown command '" << command << "'\n";
        printUsage(argv[0]);
        return 1;
    }
}
