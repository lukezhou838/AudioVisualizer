#include "AudioEngine.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <cmath>
#include <algorithm>

#pragma comment(lib, "avrt.lib")

namespace avrt {

// Helper to convert wide string to narrow
static std::string wideToNarrow(const wchar_t* wide) {
    if (!wide) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    std::string result(len - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, result.data(), len, nullptr, nullptr);
    return result;
}

AudioEngine::AudioEngine() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
}

AudioEngine::~AudioEngine() {
    shutdown();
    CoUninitialize();
}

std::vector<AudioDeviceInfo> AudioEngine::getInputDevices() {
    std::vector<AudioDeviceInfo> devices;
    
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                   CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   (void**)&enumerator);
    if (FAILED(hr)) return devices;
    
    IMMDeviceCollection* collection = nullptr;
    hr = enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr)) {
        enumerator->Release();
        return devices;
    }
    
    // Get default device
    IMMDevice* defaultDevice = nullptr;
    enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &defaultDevice);
    wchar_t* defaultId = nullptr;
    if (defaultDevice) {
        defaultDevice->GetId(&defaultId);
    }
    
    UINT count = 0;
    collection->GetCount(&count);
    
    for (UINT i = 0; i < count; ++i) {
        IMMDevice* device = nullptr;
        if (SUCCEEDED(collection->Item(i, &device))) {
            AudioDeviceInfo info;
            info.id = static_cast<int>(i);
            
            // Get device ID
            wchar_t* deviceId = nullptr;
            device->GetId(&deviceId);
            info.isDefault = defaultId && wcscmp(deviceId, defaultId) == 0;
            CoTaskMemFree(deviceId);
            
            // Get device name
            IPropertyStore* props = nullptr;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
                PROPVARIANT varName;
                PropVariantInit(&varName);
                if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName))) {
                    info.name = wideToNarrow(varName.pwszVal);
                    PropVariantClear(&varName);
                }
                props->Release();
            }
            
            // Get channel count
            IAudioClient* client = nullptr;
            if (SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client))) {
                WAVEFORMATEX* format = nullptr;
                if (SUCCEEDED(client->GetMixFormat(&format))) {
                    info.maxInputChannels = format->nChannels;
                    info.maxOutputChannels = 0;
                    info.defaultSampleRate = format->nSamplesPerSec;
                    CoTaskMemFree(format);
                }
                client->Release();
            }
            
            devices.push_back(info);
            device->Release();
        }
    }
    
    if (defaultId) CoTaskMemFree(defaultId);
    if (defaultDevice) defaultDevice->Release();
    collection->Release();
    enumerator->Release();
    
    return devices;
}

std::vector<AudioDeviceInfo> AudioEngine::getOutputDevices() {
    std::vector<AudioDeviceInfo> devices;
    
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                   CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   (void**)&enumerator);
    if (FAILED(hr)) return devices;
    
    IMMDeviceCollection* collection = nullptr;
    hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr)) {
        enumerator->Release();
        return devices;
    }
    
    // Get default device
    IMMDevice* defaultDevice = nullptr;
    enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &defaultDevice);
    wchar_t* defaultId = nullptr;
    if (defaultDevice) {
        defaultDevice->GetId(&defaultId);
    }
    
    UINT count = 0;
    collection->GetCount(&count);
    
    for (UINT i = 0; i < count; ++i) {
        IMMDevice* device = nullptr;
        if (SUCCEEDED(collection->Item(i, &device))) {
            AudioDeviceInfo info;
            info.id = static_cast<int>(i);
            
            // Get device ID
            wchar_t* deviceId = nullptr;
            device->GetId(&deviceId);
            info.isDefault = defaultId && wcscmp(deviceId, defaultId) == 0;
            CoTaskMemFree(deviceId);
            
            // Get device name
            IPropertyStore* props = nullptr;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
                PROPVARIANT varName;
                PropVariantInit(&varName);
                if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName))) {
                    info.name = wideToNarrow(varName.pwszVal);
                    PropVariantClear(&varName);
                }
                props->Release();
            }
            
            // Get channel count
            IAudioClient* client = nullptr;
            if (SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client))) {
                WAVEFORMATEX* format = nullptr;
                if (SUCCEEDED(client->GetMixFormat(&format))) {
                    info.maxInputChannels = 0;
                    info.maxOutputChannels = format->nChannels;
                    info.defaultSampleRate = format->nSamplesPerSec;
                    CoTaskMemFree(format);
                }
                client->Release();
            }
            
            devices.push_back(info);
            device->Release();
        }
    }
    
    if (defaultId) CoTaskMemFree(defaultId);
    if (defaultDevice) defaultDevice->Release();
    collection->Release();
    enumerator->Release();
    
    return devices;
}

bool AudioEngine::initialize(int inputDeviceId, int outputDeviceId, int sampleRate, int bufferSize) {
    m_sampleRate = sampleRate;
    m_bufferSize = bufferSize;
    
    return initializeWASAPI(inputDeviceId, outputDeviceId);
}

bool AudioEngine::initializeWASAPI(int inputDeviceId, int outputDeviceId) {
    HRESULT hr;
    
    std::cout << "\n=== Audio Engine Initialization ===\n";
    std::cout << "Requested input device ID: " << inputDeviceId << "\n";
    std::cout << "Requested output device ID: " << outputDeviceId << "\n";
    
    // Create device enumerator
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof(IMMDeviceEnumerator), (void**)&m_deviceEnumerator);
    if (FAILED(hr)) {
        std::cerr << "Failed to create device enumerator: 0x" << std::hex << hr << std::endl;
        return false;
    }
    
    // Get input device (CAPTURE device - for recording)
    if (inputDeviceId >= 0) {
        IMMDeviceCollection* collection = nullptr;
        hr = m_deviceEnumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection);
        if (SUCCEEDED(hr)) {
            UINT count = 0;
            collection->GetCount(&count);
            std::cout << "Found " << count << " capture devices\n";
            
            if (inputDeviceId < static_cast<int>(count)) {
                hr = collection->Item(inputDeviceId, &m_inputDevice);
            } else {
                std::cerr << "Input device ID " << inputDeviceId << " out of range (max " << count - 1 << ")\n";
                hr = E_FAIL;
            }
            collection->Release();
        }
        if (FAILED(hr)) {
            std::cout << "Falling back to default capture device\n";
            hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &m_inputDevice);
        }
    } else {
        std::cout << "Using default capture device\n";
        hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &m_inputDevice);
    }
    
    if (FAILED(hr) || !m_inputDevice) {
        std::cerr << "Failed to get input device: 0x" << std::hex << hr << std::endl;
        return false;
    }
    
    // Print selected input device name
    {
        IPropertyStore* props = nullptr;
        if (SUCCEEDED(m_inputDevice->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT varName;
            PropVariantInit(&varName);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName))) {
                std::cout << "Selected INPUT device: " << wideToNarrow(varName.pwszVal) << "\n";
                PropVariantClear(&varName);
            }
            props->Release();
        }
    }
    
    // Get output device
    if (outputDeviceId >= 0) {
        IMMDeviceCollection* collection = nullptr;
        hr = m_deviceEnumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
        if (SUCCEEDED(hr)) {
            UINT count = 0;
            collection->GetCount(&count);
            std::cout << "Found " << count << " render devices\n";
            
            if (outputDeviceId < static_cast<int>(count)) {
                hr = collection->Item(outputDeviceId, &m_outputDevice);
            } else {
                std::cerr << "Output device ID " << outputDeviceId << " out of range (max " << count - 1 << ")\n";
                hr = E_FAIL;
            }
            collection->Release();
        }
        if (FAILED(hr)) {
            std::cout << "Falling back to default render device\n";
            hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eRender, eConsole, &m_outputDevice);
        }
    } else {
        std::cout << "Using default render device\n";
        hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eRender, eConsole, &m_outputDevice);
    }
    
    if (FAILED(hr) || !m_outputDevice) {
        std::cerr << "Failed to get output device: 0x" << std::hex << hr << std::endl;
        return false;
    }
    
    // Print selected output device name
    {
        IPropertyStore* props = nullptr;
        if (SUCCEEDED(m_outputDevice->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT varName;
            PropVariantInit(&varName);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName))) {
                std::cout << "Selected OUTPUT device: " << wideToNarrow(varName.pwszVal) << "\n";
                PropVariantClear(&varName);
            }
            props->Release();
        }
    }
    
    // Activate input client
    hr = m_inputDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&m_inputClient);
    if (FAILED(hr)) {
        std::cerr << "Failed to activate input client" << std::endl;
        return false;
    }
    
    // Activate output client
    hr = m_outputDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&m_outputClient);
    if (FAILED(hr)) {
        std::cerr << "Failed to activate output client" << std::endl;
        return false;
    }
    
    // Set up audio format (32-bit float, stereo)
    WAVEFORMATEXTENSIBLE wfx = {};
    wfx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wfx.Format.nChannels = 2;
    wfx.Format.nSamplesPerSec = m_sampleRate;
    wfx.Format.wBitsPerSample = 32;
    wfx.Format.nBlockAlign = wfx.Format.nChannels * wfx.Format.wBitsPerSample / 8;
    wfx.Format.nAvgBytesPerSec = wfx.Format.nSamplesPerSec * wfx.Format.nBlockAlign;
    wfx.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    wfx.Samples.wValidBitsPerSample = 32;
    wfx.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    wfx.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    
    m_inputChannels = 2;
    m_outputChannels = 2;
    
    // Get and print native formats of both devices for diagnostics
    std::cout << "\n--- Audio Device Format Analysis ---\n";
    {
        WAVEFORMATEX* inputMixFormat = nullptr;
        WAVEFORMATEX* outputMixFormat = nullptr;
        m_inputClient->GetMixFormat(&inputMixFormat);
        m_outputClient->GetMixFormat(&outputMixFormat);
        
        if (inputMixFormat) {
            std::cout << "INPUT device native format:  " 
                      << inputMixFormat->nSamplesPerSec << " Hz, "
                      << inputMixFormat->nChannels << " ch, "
                      << inputMixFormat->wBitsPerSample << " bits\n";
        }
        if (outputMixFormat) {
            std::cout << "OUTPUT device native format: " 
                      << outputMixFormat->nSamplesPerSec << " Hz, "
                      << outputMixFormat->nChannels << " ch, "
                      << outputMixFormat->wBitsPerSample << " bits\n";
        }
        
        // Check for sample rate mismatch (common cause of crackling!)
        if (inputMixFormat && outputMixFormat) {
            if (inputMixFormat->nSamplesPerSec != outputMixFormat->nSamplesPerSec) {
                std::cout << "⚠ WARNING: Sample rate mismatch between devices!\n";
                std::cout << "  This may cause crackling or pitch drift.\n";
                std::cout << "  Consider setting both devices to the same sample rate in Windows Sound settings.\n";
            } else {
                std::cout << "✓ Sample rates match\n";
            }
        }
        
        std::cout << "Requested format: " << m_sampleRate << " Hz, 2 ch, 32 bits\n";
        std::cout << "--------------------------------------\n\n";
        
        if (inputMixFormat) CoTaskMemFree(inputMixFormat);
        if (outputMixFormat) CoTaskMemFree(outputMixFormat);
    }
    
    // Calculate buffer duration (in 100ns units)
    REFERENCE_TIME bufferDuration = static_cast<REFERENCE_TIME>(
        10000000.0 * m_bufferSize / m_sampleRate);
    
    // Initialize input client - standard capture mode
    hr = m_inputClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                    0,  // No special flags
                                    bufferDuration, 0,
                                    (WAVEFORMATEX*)&wfx, nullptr);
    if (FAILED(hr)) {
        std::cout << "Requested format not supported, trying device mix format...\n";
        // Try with device's mix format
        WAVEFORMATEX* mixFormat = nullptr;
        m_inputClient->GetMixFormat(&mixFormat);
        if (mixFormat) {
            std::cout << "Device mix format: " << mixFormat->nSamplesPerSec << " Hz, " 
                      << mixFormat->nChannels << " ch, " << mixFormat->wBitsPerSample << " bits\n";
            hr = m_inputClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                           0,
                                           bufferDuration, 0,
                                           mixFormat, nullptr);
            m_sampleRate = mixFormat->nSamplesPerSec;
            m_inputChannels = mixFormat->nChannels;
            CoTaskMemFree(mixFormat);
        }
    }
    
    if (FAILED(hr)) {
        std::cerr << "Failed to initialize input client: 0x" << std::hex << hr << std::endl;
        return false;
    }
    
    // Get capture client
    hr = m_inputClient->GetService(__uuidof(IAudioCaptureClient), (void**)&m_captureClient);
    if (FAILED(hr)) {
        std::cerr << "Failed to get capture client" << std::endl;
        return false;
    }
    
    // Initialize output client - use polling mode (no event callback)
    hr = m_outputClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                     0,  // No flags - polling mode
                                     bufferDuration, 0,
                                     (WAVEFORMATEX*)&wfx, nullptr);
    if (FAILED(hr)) {
        WAVEFORMATEX* mixFormat = nullptr;
        m_outputClient->GetMixFormat(&mixFormat);
        if (mixFormat) {
            hr = m_outputClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                            0,  // No flags - polling mode
                                            bufferDuration, 0,
                                            mixFormat, nullptr);
            m_outputChannels = mixFormat->nChannels;
            CoTaskMemFree(mixFormat);
        }
    }
    
    if (FAILED(hr)) {
        std::cerr << "Failed to initialize output client: 0x" << std::hex << hr << std::endl;
        return false;
    }
    
    // Get render client
    hr = m_outputClient->GetService(__uuidof(IAudioRenderClient), (void**)&m_renderClient);
    if (FAILED(hr)) {
        std::cerr << "Failed to get render client" << std::endl;
        return false;
    }
    
    // Allocate buffers
    m_inputBuffer.resize(m_bufferSize * m_inputChannels);
    m_outputBuffer.resize(m_bufferSize * m_outputChannels);
    
    // Get actual buffer sizes from WASAPI
    UINT32 inputBufferSize = 0, outputBufferSize = 0;
    if (m_inputClient) m_inputClient->GetBufferSize(&inputBufferSize);
    if (m_outputClient) m_outputClient->GetBufferSize(&outputBufferSize);
    
    std::cout << "Audio engine initialized: " << m_sampleRate << " Hz, "
              << m_bufferSize << " samples requested\n";
    std::cout << "  WASAPI input buffer: " << inputBufferSize << " samples ("
              << std::fixed << std::setprecision(1) 
              << (1000.0 * inputBufferSize / m_sampleRate) << " ms)\n";
    std::cout << "  WASAPI output buffer: " << outputBufferSize << " samples ("
              << (1000.0 * outputBufferSize / m_sampleRate) << " ms)\n";
    std::cout << "  Channels: " << m_inputChannels << " in / " << m_outputChannels << " out\n";
    
    return true;
}

void AudioEngine::cleanupWASAPI() {
    if (m_renderClient) { m_renderClient->Release(); m_renderClient = nullptr; }
    if (m_captureClient) { m_captureClient->Release(); m_captureClient = nullptr; }
    if (m_outputClient) { m_outputClient->Release(); m_outputClient = nullptr; }
    if (m_inputClient) { m_inputClient->Release(); m_inputClient = nullptr; }
    if (m_outputDevice) { m_outputDevice->Release(); m_outputDevice = nullptr; }
    if (m_inputDevice) { m_inputDevice->Release(); m_inputDevice = nullptr; }
    if (m_deviceEnumerator) { m_deviceEnumerator->Release(); m_deviceEnumerator = nullptr; }
}

void AudioEngine::shutdown() {
    stop();
    cleanupWASAPI();
}

bool AudioEngine::start() {
    if (m_running) return true;
    
    m_shouldStop = false;
    m_running = true;
    
    // Start audio streams
    if (m_inputClient) m_inputClient->Start();
    if (m_outputClient) m_outputClient->Start();
    
    // Start audio thread
    m_audioThread = std::thread(&AudioEngine::audioThread, this);
    
    // Set thread priority
    HANDLE hTask = nullptr;
    DWORD taskIndex = 0;
    hTask = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    
    return true;
}

void AudioEngine::stop() {
    if (!m_running) return;
    
    m_shouldStop = true;
    
    if (m_audioThread.joinable()) {
        m_audioThread.join();
    }
    
    if (m_inputClient) m_inputClient->Stop();
    if (m_outputClient) m_outputClient->Stop();
    
    m_running = false;
}

void AudioEngine::audioThread() {
    // Set thread priority
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    
    uint64_t totalSamples = 0;
    int debugCounter = 0;
    
    // Local counters for periodic reporting
    uint64_t localDroppedFrames = 0;
    uint64_t localGetBufferFails = 0;
    uint64_t localWrites = 0;
    uint64_t localClipped = 0;
    uint64_t localNaN = 0;
    float localOutputPeak = 0.0f;
    int localMinAvailable = 99999;
    int localMaxPadding = 0;
    auto lastReportTime = std::chrono::steady_clock::now();
    
    // Get actual WASAPI buffer size for reference
    UINT32 wasapiBufferSize = 0;
    if (m_outputClient) m_outputClient->GetBufferSize(&wasapiBufferSize);
    
    while (!m_shouldStop) {
        auto startTime = std::chrono::high_resolution_clock::now();
        
        // Get captured audio
        UINT32 packetLength = 0;
        HRESULT hr = m_captureClient->GetNextPacketSize(&packetLength);
        
        if (FAILED(hr)) {
            if (debugCounter++ % 1000 == 0) {
                std::cerr << "GetNextPacketSize failed: 0x" << std::hex << hr << std::dec << std::endl;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        
        while (packetLength > 0) {
            BYTE* data = nullptr;
            UINT32 numFrames = 0;
            DWORD flags = 0;
            
            hr = m_captureClient->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr);
            if (SUCCEEDED(hr) && numFrames > 0) {
                totalSamples += numFrames;
                m_samplesReceived = totalSamples;
                
                // Copy input data and calculate peak
                float peak = 0.0f;
                if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data != nullptr) {
                    const float* inputData = reinterpret_cast<const float*>(data);
                    size_t samplesToProcess = std::min(static_cast<size_t>(numFrames * m_inputChannels), 
                                                        m_inputBuffer.size());
                    
                    for (size_t i = 0; i < samplesToProcess; ++i) {
                        m_inputBuffer[i] = inputData[i];
                        float absVal = std::abs(inputData[i]);
                        if (absVal > peak) peak = absVal;
                    }
                } else {
                    std::fill(m_inputBuffer.begin(), m_inputBuffer.end(), 0.0f);
                }
                
                m_inputPeak = peak;
                
                // Call processing callback
                if (m_callback) {
                    m_callback(m_inputBuffer.data(), m_outputBuffer.data(), numFrames);
                }
                
                m_captureClient->ReleaseBuffer(numFrames);
                
                // === WASAPI OUTPUT - THE CRITICAL SECTION ===
                UINT32 padding = 0;
                m_outputClient->GetCurrentPadding(&padding);
                UINT32 available = wasapiBufferSize - padding;
                
                // Track WASAPI buffer state
                if (static_cast<int>(available) < localMinAvailable) localMinAvailable = static_cast<int>(available);
                if (static_cast<int>(padding) > localMaxPadding) localMaxPadding = static_cast<int>(padding);
                
                // Check output data for issues BEFORE writing
                float outputPeak = 0.0f;
                int clippedInFrame = 0;
                int nanInFrame = 0;
                for (size_t i = 0; i < numFrames * m_outputChannels; ++i) {
                    float sample = m_outputBuffer[i];
                    
                    // Check for NaN/Inf
                    if (std::isnan(sample) || std::isinf(sample)) {
                        nanInFrame++;
                        m_outputBuffer[i] = 0.0f;  // Replace with silence
                    }
                    // Check for clipping
                    else if (sample > 1.0f || sample < -1.0f) {
                        clippedInFrame++;
                        // Clamp to prevent harsh distortion
                        m_outputBuffer[i] = std::clamp(sample, -1.0f, 1.0f);
                    }
                    
                    float absVal = std::abs(m_outputBuffer[i]);
                    if (absVal > outputPeak) outputPeak = absVal;
                }
                localClipped += clippedInFrame;
                localNaN += nanInFrame;
                if (outputPeak > localOutputPeak) localOutputPeak = outputPeak;
                
                // Write to WASAPI
                if (available >= numFrames) {
                    BYTE* outputData = nullptr;
                    hr = m_renderClient->GetBuffer(numFrames, &outputData);
                    if (SUCCEEDED(hr)) {
                        float* outPtr = reinterpret_cast<float*>(outputData);
                        std::copy(m_outputBuffer.begin(), 
                                  m_outputBuffer.begin() + numFrames * m_outputChannels,
                                  outPtr);
                        m_renderClient->ReleaseBuffer(numFrames, 0);
                        localWrites++;
                    } else {
                        localGetBufferFails++;
                    }
                } else {
                    // FRAMES ARE BEING DROPPED! This will cause crackling!
                    localDroppedFrames += numFrames;
                }
            } else if (FAILED(hr)) {
                if (debugCounter++ % 1000 == 0) {
                    std::cerr << "GetBuffer failed: 0x" << std::hex << hr << std::dec << std::endl;
                }
            }
            
            m_captureClient->GetNextPacketSize(&packetLength);
        }
        
        // Calculate CPU load
        auto endTime = std::chrono::high_resolution_clock::now();
        double elapsed = std::chrono::duration<double, std::milli>(endTime - startTime).count();
        double bufferTime = 1000.0 * m_bufferSize / m_sampleRate;
        m_cpuLoad = static_cast<float>(elapsed / bufferTime);
        
        // === WASAPI DIAGNOSTICS REPORT ===
        auto now = std::chrono::steady_clock::now();
        auto timeSinceReport = std::chrono::duration_cast<std::chrono::seconds>(now - lastReportTime).count();
        if (timeSinceReport >= 2) {  // Report every 2 seconds
            // Update atomic counters
            m_wasapiDroppedFrames += localDroppedFrames;
            m_wasapiGetBufferFails += localGetBufferFails;
            m_wasapiWriteCount += localWrites;
            m_clippedSamples += localClipped;
            m_nanSamples += localNaN;
            m_outputPeak = localOutputPeak;
            m_minWasapiAvailable = localMinAvailable;
            m_maxWasapiPadding = localMaxPadding;
            
            // Print WASAPI-level diagnostics
            std::cout << "\n=== WASAPI OUTPUT DIAGNOSTICS (closest to hardware) ===\n";
            std::cout << "WASAPI buffer: " << wasapiBufferSize << " frames, "
                      << "available: min=" << localMinAvailable << ", padding: max=" << localMaxPadding << "\n";
            std::cout << "Output: writes=" << localWrites << ", DROPPED=" << localDroppedFrames;
            if (localDroppedFrames > 0) std::cout << " *** CRACKLING SOURCE! ***";
            std::cout << "\n";
            std::cout << "GetBuffer fails: " << localGetBufferFails << "\n";
            std::cout << "Audio issues: clipped=" << localClipped << ", NaN/Inf=" << localNaN << "\n";
            std::cout << "Output peak: " << std::fixed << std::setprecision(3) << localOutputPeak;
            if (localOutputPeak > 0.99f) std::cout << " (near clipping!)";
            std::cout << "\n";
            
            // Health assessment
            std::cout << "WASAPI Status: ";
            if (localDroppedFrames == 0 && localGetBufferFails == 0 && localNaN == 0) {
                std::cout << "✓ HEALTHY\n";
            } else if (localDroppedFrames > 0) {
                std::cout << "✗ DROPPING FRAMES - WASAPI buffer full!\n";
                std::cout << "  → Output device can't keep up or buffer too small\n";
            } else if (localNaN > 0) {
                std::cout << "✗ CORRUPT AUDIO DATA (NaN/Inf detected)\n";
            } else {
                std::cout << "⚠ ISSUES DETECTED\n";
            }
            std::cout << "======================================================\n\n";
            
            // Reset local counters
            localDroppedFrames = 0;
            localGetBufferFails = 0;
            localWrites = 0;
            localClipped = 0;
            localNaN = 0;
            localOutputPeak = 0.0f;
            localMinAvailable = 99999;
            localMaxPadding = 0;
            lastReportTime = now;
        }
        
        // Sleep to avoid busy-waiting
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

double AudioEngine::getLatencyMs() const {
    return 1000.0 * m_bufferSize / m_sampleRate;
}

} // namespace avrt
