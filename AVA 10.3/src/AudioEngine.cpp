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
#include <cmath>
#include <algorithm>
#include <sstream>
#include <cctype>
#include <cstring>

#if HAVE_ASIO
#include "asiosys.h"
#include "asio.h"
#include "asiodrivers.h"

extern AsioDrivers* asioDrivers;

static ASIOSampleRate makeAsioSampleRate(double value) {
    ASIOSampleRate rate{};
    std::memcpy(&rate, &value, sizeof(double));
    return rate;
}

static double readAsioSampleRate(const ASIOSampleRate& rate) {
    double value = 0.0;
    std::memcpy(&value, &rate, sizeof(double));
    return value;
}
#endif

#pragma comment(lib, "avrt.lib")

namespace avrt {

#if HAVE_ASIO
struct AsioState {
    bool initialized = false;
    long bufferSize = 0;
    ASIOBufferInfo bufferInfos[4] = {};
    ASIOCallbacks callbacks = {};
    ASIOSampleType inputTypes[2] = { ASIOSTFloat32LSB, ASIOSTFloat32LSB };
    ASIOSampleType outputTypes[2] = { ASIOSTFloat32LSB, ASIOSTFloat32LSB };
    char driverName[64] = {};
    // Actual ASIO channel numbers mapped to our stereo pair
    int inputChannelL  = 0;
    int inputChannelR  = 1;
    int outputChannelL = 0;
    int outputChannelR = 1;
};

static AudioEngine* g_asioEngine = nullptr;

static float readAsioSample(void* buffer, ASIOSampleType type, long frameIndex) {
    switch (type) {
        case ASIOSTFloat32LSB: {
            const float* ptr = reinterpret_cast<const float*>(buffer);
            return ptr[frameIndex];
        }
        case ASIOSTInt32LSB: {
            const int32_t* ptr = reinterpret_cast<const int32_t*>(buffer);
            return static_cast<float>(ptr[frameIndex] / 2147483648.0);
        }
        case ASIOSTInt16LSB: {
            const int16_t* ptr = reinterpret_cast<const int16_t*>(buffer);
            return static_cast<float>(ptr[frameIndex] / 32768.0f);
        }
        default:
            return 0.0f;
    }
}

static void writeAsioSample(void* buffer, ASIOSampleType type, long frameIndex, float value) {
    float clamped = std::clamp(value, -1.0f, 1.0f);
    switch (type) {
        case ASIOSTFloat32LSB: {
            float* ptr = reinterpret_cast<float*>(buffer);
            ptr[frameIndex] = clamped;
            break;
        }
        case ASIOSTInt32LSB: {
            int32_t* ptr = reinterpret_cast<int32_t*>(buffer);
            ptr[frameIndex] = static_cast<int32_t>(clamped * 2147483647.0f);
            break;
        }
        case ASIOSTInt16LSB: {
            int16_t* ptr = reinterpret_cast<int16_t*>(buffer);
            ptr[frameIndex] = static_cast<int16_t>(clamped * 32767.0f);
            break;
        }
        default:
            break;
    }
}

static void asioBufferSwitch(long doubleBufferIndex, ASIOBool directProcess) {
    (void)directProcess;
    if (g_asioEngine) {
        g_asioEngine->processAsioBuffer(doubleBufferIndex);
    }
}

static ASIOTime* asioBufferSwitchTimeInfo(ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess) {
    (void)params;
    asioBufferSwitch(doubleBufferIndex, directProcess);
    return nullptr;
}

static void asioSampleRateDidChange(ASIOSampleRate sRate) {
    (void)sRate;
}

static long asioMessage(long selector, long value, void* message, double* opt) {
    (void)value;
    (void)message;
    (void)opt;
    switch (selector) {
        case kAsioSupportsTimeInfo:
        case kAsioSupportsTimeCode:
            return 1;
        default:
            return 0;
    }
}
#endif

// Helper to convert wide string to narrow
static std::string wideToNarrow(const wchar_t* wide) {
    if (!wide) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    std::string result(len - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, result.data(), len, nullptr, nullptr);
    return result;
}

AudioEngine::AudioEngine() {
    // ASIO drivers with ThreadingModel=Apartment REQUIRE an STA (Single-Threaded
    // Apartment). COINIT_MULTITHREADED (MTA) causes CoCreateInstance to fail for
    // Apartment-threaded in-proc servers (e.g. ASIO4ALL) because COM cannot host
    // them without an STA message pump. WASAPI works fine in STA too.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    m_comInitialized = (hr == S_OK || hr == S_FALSE);
}

AudioEngine::~AudioEngine() {
    shutdown();
    if (m_comInitialized) {
        CoUninitialize();
    }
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

bool AudioEngine::isAsioAvailable() {
    HKEY key = nullptr;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\ASIO", 0, KEY_READ, &key);
    if (result != ERROR_SUCCESS) {
        return false;
    }

    DWORD subKeyCount = 0;
    result = RegQueryInfoKeyA(key, nullptr, nullptr, nullptr, &subKeyCount, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);

    return result == ERROR_SUCCESS && subKeyCount > 0;
}

void AudioEngine::setAsioError(const char* message) {
    m_lastAsioError = message ? message : "";
}

bool AudioEngine::openAsioControlPanel() {
#if HAVE_ASIO
    if (m_usingAsio) {
        return ASIOControlPanel() == ASE_OK;
    }

    setAsioError("ASIO not active");
    if (!isAsioAvailable()) {
        setAsioError("No ASIO drivers registered");
        return false;
    }

    if (!asioDrivers) {
        asioDrivers = new AsioDrivers();
    }
    if (!asioDrivers) {
        setAsioError("Failed to create ASIO driver manager");
        return false;
    }

    char nameStorage[64][64] = {};
    char* names[64] = {};
    for (int i = 0; i < 64; ++i) names[i] = nameStorage[i];
    long count = asioDrivers->getDriverNames(names, 64);
    if (count <= 0) {
        setAsioError("No ASIO drivers found");
        return false;
    }

    // Try all registered drivers in order
    bool cpDriverLoaded = false;
    for (int i = 0; i < count; ++i) {
        if (asioDrivers->loadDriver(names[i])) {
            cpDriverLoaded = true;
            break;
        }
    }
    if (!cpDriverLoaded) {
        setAsioError("No ASIO driver could be loaded for control panel");
        return false;
    }

    ASIODriverInfo driverInfo = {};
    driverInfo.asioVersion = 2;
    driverInfo.sysRef = GetDesktopWindow();
    if (ASIOInit(&driverInfo) != ASE_OK) {
        asioDrivers->removeCurrentDriver();
        setAsioError("ASIOInit failed");
        return false;
    }

    bool ok = (ASIOControlPanel() == ASE_OK);
    ASIOExit();
    asioDrivers->removeCurrentDriver();
    if (!ok) {
        setAsioError("ASIOControlPanel failed");
    }
    return ok;
#endif
    return false;
}

bool AudioEngine::initializeASIO(int inputDeviceId, int outputDeviceId) {
    (void)inputDeviceId;
    (void)outputDeviceId;
#if !HAVE_ASIO
    return false;
#else
    setAsioError("");
    m_asio = std::make_unique<AsioState>();

    if (!asioDrivers) {
        asioDrivers = new AsioDrivers();
    }
    if (!asioDrivers) {
        setAsioError("Failed to create ASIO driver manager");
        return false;
    }

    char nameStorage[64][64] = {};
    char* names[64] = {};
    for (int i = 0; i < 64; ++i) names[i] = nameStorage[i];
    long count = asioDrivers->getDriverNames(names, 64);
    if (count <= 0) {
        setAsioError("No ASIO drivers found");
        return false;
    }

    // Build try order: preferred driver name first (if set), then all others.
    // Case-insensitive substring match against registered driver names.
    std::vector<int> tryOrder;
    int preferredIndex = -1;
    if (!m_preferredDriverName.empty()) {
        std::string prefLow = m_preferredDriverName;
        std::transform(prefLow.begin(), prefLow.end(), prefLow.begin(), ::tolower);
        for (int i = 0; i < count; ++i) {
            std::string n = names[i];
            std::transform(n.begin(), n.end(), n.begin(), ::tolower);
            if (n.find(prefLow) != std::string::npos) { preferredIndex = i; break; }
        }
    }
    if (preferredIndex >= 0) tryOrder.push_back(preferredIndex);
    // Fallback order: outputDeviceId hint, then everything else
    int startIndex = (outputDeviceId >= 0 && outputDeviceId < count) ? outputDeviceId : 0;
    if (startIndex != preferredIndex) tryOrder.push_back(startIndex);
    for (int i = 0; i < count; ++i) {
        if (i != preferredIndex && i != startIndex) tryOrder.push_back(i);
    }

    bool driverReady = false;
    for (int idx : tryOrder) {
        std::strncpy(m_asio->driverName, names[idx], sizeof(m_asio->driverName) - 1);
        std::cerr << "[ASIO] Trying driver " << (idx+1) << "/" << count
                  << ": " << m_asio->driverName << "\n";

        if (!asioDrivers->loadDriver(m_asio->driverName)) {
            std::cerr << "[ASIO]   loadDriver FAILED (COM/DLL error)\n";
            continue;
        }

        ASIODriverInfo driverInfoProbe = {};
        driverInfoProbe.asioVersion = 2;
        driverInfoProbe.sysRef = GetDesktopWindow();
        if (ASIOInit(&driverInfoProbe) != ASE_OK) {
            std::cerr << "[ASIO]   ASIOInit FAILED (hardware not connected?)\n";
            asioDrivers->removeCurrentDriver();
            continue;
        }

        long inCh = 0, outCh = 0;
        if (ASIOGetChannels(&inCh, &outCh) != ASE_OK || inCh < 1 || outCh < 1) {
            std::cerr << "[ASIO]   ASIOGetChannels FAILED (in=" << inCh << " out=" << outCh << ")\n";
            ASIOExit();
            asioDrivers->removeCurrentDriver();
            continue;
        }

        std::cerr << "[ASIO]   Driver ready: " << inCh << " in, " << outCh << " out channels\n";
        driverReady = true;
        break;
    }

    if (!driverReady) {
        setAsioError("No working ASIO driver found. Connect your audio interface, or install/configure ASIO4ALL or FlexASIO.");
        return false;
    }

    // Re-query channels after successful init (already done above, but re-read for clarity)
    long inChannels = 0;
    long outChannels = 0;
    ASIOGetChannels(&inChannels, &outChannels);
    m_inputChannels  = std::min(static_cast<int>(inChannels),  2);
    m_outputChannels = std::min(static_cast<int>(outChannels), 2);

    long minSize = 0;
    long maxSize = 0;
    long preferredSize = 0;
    long granularity = 0;
    if (ASIOGetBufferSize(&minSize, &maxSize, &preferredSize, &granularity) != ASE_OK) {
        ASIOExit();
        asioDrivers->removeCurrentDriver();
        setAsioError("ASIOGetBufferSize failed");
        return false;
    }

    long chosenSize = static_cast<long>(m_bufferSize);
    std::cerr << "[ASIO] Buffer range: min=" << minSize << " preferred=" << preferredSize
              << " max=" << maxSize << " (requested=" << chosenSize << ")\n";
    if (chosenSize < minSize || chosenSize > maxSize) {
        chosenSize = preferredSize;
        std::cerr << "[ASIO]   Requested size out of range, using preferred=" << preferredSize << "\n";
    }
    if (chosenSize <= 0) {
        chosenSize = preferredSize > 0 ? preferredSize : 256;
    }

    ASIOSampleRate sr = makeAsioSampleRate(static_cast<double>(m_sampleRate));
    if (ASIOSetSampleRate(sr) != ASE_OK) {
        ASIOSampleRate actualSr = makeAsioSampleRate(0.0);
        if (ASIOGetSampleRate(&actualSr) == ASE_OK) {
            double sampleRateValue = readAsioSampleRate(actualSr);
            if (sampleRateValue > 0.0) {
                m_sampleRate = static_cast<int>(sampleRateValue);
            }
        } else {
            setAsioError("ASIOSetSampleRate failed and ASIOGetSampleRate failed");
        }
    }

    // ---- Select which ASIO channels to map to our stereo pair ----------------
    // ASIO4ALL and similar aggregate drivers expose channels from every WDM
    // device (e.g. 32 inputs).  Enumerate all channel names and pick the pair
    // whose name best matches the user-configured device preference.
    auto findChannelPair = [&](bool isInput, long totalChannels,
                               const std::string& preference,
                               int& outL, int& outR) {
        std::ostringstream allNames;
        int firstMatch = -1;
        for (long ch = 0; ch < totalChannels; ++ch) {
            ASIOChannelInfo info = {};
            info.channel    = ch;
            info.isInput    = isInput ? ASIOTrue : ASIOFalse;
            ASIOGetChannelInfo(&info);
            std::string name(info.name);
            allNames << "  ch" << ch << ": " << name << "\n";
            if (firstMatch < 0 && !preference.empty()) {
                // Case-insensitive substring match
                std::string lower = name;
                std::string prefLower = preference;
                std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
                std::transform(prefLower.begin(), prefLower.end(), prefLower.begin(), ::tolower);
                if (lower.find(prefLower) != std::string::npos) {
                    firstMatch = static_cast<int>(ch);
                }
            }
        }
        std::cerr << "[ASIO] Available " << (isInput ? "input" : "output")
                  << " channels (" << totalChannels << " total):\n" << allNames.str();
        if (firstMatch >= 0) {
            outL = firstMatch;
            // Right channel: next channel after left (capped at max)
            outR = (firstMatch + 1 < totalChannels) ? firstMatch + 1 : firstMatch;
            std::cerr << "[ASIO] Matched \"" << preference << "\" -> ch" << outL
                      << " (L) and ch" << outR << " (R)\n";
        } else {
            std::cerr << "[ASIO] No match for \"" << preference
                      << "\", using ch" << outL << "/" << outR << " (default)\n";
        }
    };

    findChannelPair(true,  inChannels,  m_preferredInputName,
                    m_asio->inputChannelL,  m_asio->inputChannelR);
    findChannelPair(false, outChannels, m_preferredOutputName,
                    m_asio->outputChannelL, m_asio->outputChannelR);
    // ---------------------------------------------------------------------------

    for (int ch = 0; ch < 2; ++ch) {
        m_asio->bufferInfos[ch].isInput = ASIOTrue;
        m_asio->bufferInfos[ch].channelNum = (ch == 0) ? m_asio->inputChannelL : m_asio->inputChannelR;
        m_asio->bufferInfos[ch].buffers[0] = nullptr;
        m_asio->bufferInfos[ch].buffers[1] = nullptr;
    }
    for (int ch = 0; ch < 2; ++ch) {
        m_asio->bufferInfos[2 + ch].isInput = ASIOFalse;
        m_asio->bufferInfos[2 + ch].channelNum = (ch == 0) ? m_asio->outputChannelL : m_asio->outputChannelR;
        m_asio->bufferInfos[2 + ch].buffers[0] = nullptr;
        m_asio->bufferInfos[2 + ch].buffers[1] = nullptr;
    }

    m_asio->callbacks.bufferSwitch = asioBufferSwitch;
    m_asio->callbacks.bufferSwitchTimeInfo = asioBufferSwitchTimeInfo;
    m_asio->callbacks.sampleRateDidChange = asioSampleRateDidChange;
    m_asio->callbacks.asioMessage = asioMessage;

    if (ASIOCreateBuffers(m_asio->bufferInfos, 4, chosenSize, &m_asio->callbacks) != ASE_OK) {
        ASIOExit();
        asioDrivers->removeCurrentDriver();
        setAsioError("ASIOCreateBuffers failed");
        return false;
    }

    for (int ch = 0; ch < 2; ++ch) {
        ASIOChannelInfo channelInfoIn = {};
        channelInfoIn.channel = ch;
        channelInfoIn.isInput = ASIOTrue;
        ASIOGetChannelInfo(&channelInfoIn);
        m_asio->inputTypes[ch] = channelInfoIn.type;

        ASIOChannelInfo channelInfoOut = {};
        channelInfoOut.channel = ch;
        channelInfoOut.isInput = ASIOFalse;
        ASIOGetChannelInfo(&channelInfoOut);
        m_asio->outputTypes[ch] = channelInfoOut.type;
    }

    m_asio->bufferSize = chosenSize;
    m_bufferSize = static_cast<int>(chosenSize);
    // m_inputChannels / m_outputChannels already set from ASIOGetChannels above

    float latencyMs = (static_cast<float>(chosenSize) / static_cast<float>(m_sampleRate)) * 1000.0f;
    std::cerr << "[ASIO] Buffer: " << chosenSize << " samples @ " << m_sampleRate
              << " Hz = " << latencyMs << " ms one-way latency\n";

    m_inputBuffer.resize(static_cast<size_t>(m_bufferSize) * m_inputChannels, 0.0f);
    m_outputBuffer.resize(static_cast<size_t>(m_bufferSize) * m_outputChannels, 0.0f);

    m_asio->initialized = true;
    m_usingAsio = true;
    return true;
#endif
}

bool AudioEngine::initialize(int inputDeviceId, int outputDeviceId, int sampleRate, int bufferSize,
                             Backend preferredBackend) {
    m_sampleRate = sampleRate;
    m_bufferSize = bufferSize;

    if (preferredBackend == Backend::ASIO && isAsioAvailable()) {
        if (initializeASIO(inputDeviceId, outputDeviceId)) {
            m_activeBackend = Backend::ASIO;
            return true;
        }
        std::cerr << "[Audio] ASIO init failed, falling back to WASAPI\n";
    }
    if (initializeWASAPI(inputDeviceId, outputDeviceId)) {
        m_activeBackend = Backend::WASAPI;
        return true;
    }
    return false;
}

bool AudioEngine::initializeWASAPI(int inputDeviceId, int outputDeviceId) {
    HRESULT hr;
    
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
            if (inputDeviceId < static_cast<int>(count)) {
                hr = collection->Item(inputDeviceId, &m_inputDevice);
            } else {
                hr = E_FAIL;
            }
            collection->Release();
        }
        if (FAILED(hr)) {
            hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &m_inputDevice);
        }
    } else if (!m_preferredInputName.empty()) {
        // Try to match preferred input device name (case-insensitive substring)
        IMMDeviceCollection* collection = nullptr;
        hr = m_deviceEnumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection);
        bool foundPreferred = false;
        if (SUCCEEDED(hr)) {
            UINT count = 0;
            collection->GetCount(&count);
            std::string prefLower = m_preferredInputName;
            std::transform(prefLower.begin(), prefLower.end(), prefLower.begin(), ::tolower);
            for (UINT i = 0; i < count && !foundPreferred; ++i) {
                IMMDevice* device = nullptr;
                if (SUCCEEDED(collection->Item(i, &device))) {
                    IPropertyStore* props = nullptr;
                    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
                        PROPVARIANT varName;
                        PropVariantInit(&varName);
                        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName))) {
                            std::string nameLower = wideToNarrow(varName.pwszVal);
                            std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
                            if (nameLower.find(prefLower) != std::string::npos) {
                                m_inputDevice = device;
                                foundPreferred = true;
                            }
                            PropVariantClear(&varName);
                        }
                        props->Release();
                    }
                    if (!foundPreferred) device->Release();
                }
            }
            collection->Release();
        }
        if (!foundPreferred) {
            std::cout << "[Audio] Preferred input '" << m_preferredInputName << "' not found, using default\n";
            hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &m_inputDevice);
        } else {
            std::cout << "[Audio] Using preferred input device: " << m_preferredInputName << "\n";
            hr = S_OK;
        }
    } else {
        hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &m_inputDevice);
    }
    
    if (FAILED(hr) || !m_inputDevice) {
        std::cerr << "Failed to get input device: 0x" << std::hex << hr << std::endl;
        return false;
    }
    
    // Get output device
    if (outputDeviceId >= 0) {
        IMMDeviceCollection* collection = nullptr;
        hr = m_deviceEnumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
        if (SUCCEEDED(hr)) {
            UINT count = 0;
            collection->GetCount(&count);
            if (outputDeviceId < static_cast<int>(count)) {
                hr = collection->Item(outputDeviceId, &m_outputDevice);
            } else {
                hr = E_FAIL;
            }
            collection->Release();
        }
        if (FAILED(hr)) {
            hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eRender, eConsole, &m_outputDevice);
        }
    } else if (!m_preferredOutputName.empty()) {
        // Try to match preferred output device name (case-insensitive substring)
        IMMDeviceCollection* collection = nullptr;
        hr = m_deviceEnumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
        bool foundPreferred = false;
        if (SUCCEEDED(hr)) {
            UINT count = 0;
            collection->GetCount(&count);
            std::string prefLower = m_preferredOutputName;
            std::transform(prefLower.begin(), prefLower.end(), prefLower.begin(), ::tolower);
            for (UINT i = 0; i < count && !foundPreferred; ++i) {
                IMMDevice* device = nullptr;
                if (SUCCEEDED(collection->Item(i, &device))) {
                    IPropertyStore* props = nullptr;
                    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
                        PROPVARIANT varName;
                        PropVariantInit(&varName);
                        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName))) {
                            std::string nameLower = wideToNarrow(varName.pwszVal);
                            std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
                            if (nameLower.find(prefLower) != std::string::npos) {
                                m_outputDevice = device;
                                foundPreferred = true;
                            }
                            PropVariantClear(&varName);
                        }
                        props->Release();
                    }
                    if (!foundPreferred) device->Release();
                }
            }
            collection->Release();
        }
        if (!foundPreferred) {
            std::cout << "[Audio] Preferred output '" << m_preferredOutputName << "' not found, using default\n";
            hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eRender, eConsole, &m_outputDevice);
        } else {
            std::cout << "[Audio] Using preferred output device: " << m_preferredOutputName << "\n";
            hr = S_OK;
        }
    } else {
        hr = m_deviceEnumerator->GetDefaultAudioEndpoint(eRender, eConsole, &m_outputDevice);
    }
    
    if (FAILED(hr) || !m_outputDevice) {
        std::cerr << "Failed to get output device: 0x" << std::hex << hr << std::endl;
        return false;
    }
    
    // Log the actual selected device names
    auto logDeviceName = [](IMMDevice* dev, const char* label) {
        if (!dev) return;
        IPropertyStore* ps = nullptr;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &ps))) {
            PROPVARIANT vn; PropVariantInit(&vn);
            if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &vn)) && vn.pwszVal) {
                std::string nm = wideToNarrow(vn.pwszVal);
                std::cout << "[Audio] " << label << ": " << nm << "\n";
            }
            PropVariantClear(&vn);
            ps->Release();
        }
    };
    logDeviceName(m_inputDevice,  "WASAPI input  device OPENED");
    logDeviceName(m_outputDevice, "WASAPI output device OPENED");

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
    
    // Get native formats for compatibility checks
    {
        WAVEFORMATEX* inputMixFormat = nullptr;
        WAVEFORMATEX* outputMixFormat = nullptr;
        m_inputClient->GetMixFormat(&inputMixFormat);
        m_outputClient->GetMixFormat(&outputMixFormat);
        
        // Check for sample rate mismatch
        if (inputMixFormat && outputMixFormat) {
            if (inputMixFormat->nSamplesPerSec != outputMixFormat->nSamplesPerSec) {
                // Device mismatch may increase drift risk; keep runtime behavior unchanged.
            }
        }
        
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
        // Try with device's mix format
        WAVEFORMATEX* mixFormat = nullptr;
        m_inputClient->GetMixFormat(&mixFormat);
        if (mixFormat) {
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
    
    // Query the actual WASAPI buffer sizes.  In shared mode these are
    // determined by Windows and may be larger than the m_bufferSize we
    // requested (e.g. 960 or 1024 frames instead of 512).  Allocating
    // only m_bufferSize frames here and then calling the callback with
    // numFrames > m_bufferSize causes a buffer overflow crash.
    UINT32 inputBufferSize = 0, outputBufferSize = 0;
    if (m_inputClient)  m_inputClient->GetBufferSize(&inputBufferSize);
    if (m_outputClient) m_outputClient->GetBufferSize(&outputBufferSize);

    // Use whichever is larger: our requested size or the WASAPI allocation.
    UINT32 effectiveInput  = std::max(static_cast<UINT32>(m_bufferSize), inputBufferSize);
    UINT32 effectiveOutput = std::max(static_cast<UINT32>(m_bufferSize), outputBufferSize);

    m_inputBuffer.resize(effectiveInput  * static_cast<UINT32>(m_inputChannels),  0.0f);
    m_outputBuffer.resize(effectiveOutput * static_cast<UINT32>(m_outputChannels), 0.0f);

    // Record the true buffer size so latency calculations and the audio
    // thread's CPU-load estimate are accurate.
    m_bufferSize = static_cast<int>(std::max(effectiveInput, effectiveOutput));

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

void AudioEngine::cleanupASIO() {
#if HAVE_ASIO
    if (m_asio && m_asio->initialized) {
        ASIODisposeBuffers();
        ASIOExit();
        if (asioDrivers) {
            asioDrivers->removeCurrentDriver();
        }
        m_asio->initialized = false;
    }
#endif
    m_usingAsio = false;
    m_asio.reset();
    g_asioEngine = nullptr;
}

void AudioEngine::shutdown() {
    stop();
    cleanupASIO();
    cleanupWASAPI();
}

bool AudioEngine::start() {
    if (m_running) return true;
    
    m_shouldStop = false;
    m_running = true;

    if (m_usingAsio) {
#if HAVE_ASIO
        g_asioEngine = this;
        if (ASIOStart() != ASE_OK) {
            m_running = false;
            g_asioEngine = nullptr;
            return false;
        }
        return true;
#else
        m_running = false;
        return false;
#endif
    }
    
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

    if (m_usingAsio) {
#if HAVE_ASIO
        ASIOStop();
#endif
        m_running = false;
        return;
    }
    
    if (m_audioThread.joinable()) {
        m_audioThread.join();
    }
    
    if (m_inputClient) m_inputClient->Stop();
    if (m_outputClient) m_outputClient->Stop();
    
    m_running = false;
}

void AudioEngine::processAsioBuffer(long doubleBufferIndex) {
#if HAVE_ASIO
    if (!m_usingAsio || !m_asio || !m_asio->initialized) {
        return;
    }

    float peak = 0.0f;
    for (int i = 0; i < m_bufferSize; ++i) {
        float inL = readAsioSample(m_asio->bufferInfos[0].buffers[doubleBufferIndex], m_asio->inputTypes[0], i);
        float inR = readAsioSample(m_asio->bufferInfos[1].buffers[doubleBufferIndex], m_asio->inputTypes[1], i);
        m_inputBuffer[static_cast<size_t>(i) * 2] = inL;
        m_inputBuffer[static_cast<size_t>(i) * 2 + 1] = inR;
        float p = std::max(std::abs(inL), std::abs(inR));
        if (p > peak) peak = p;
    }
    m_inputPeak = peak;

    if (m_callback) {
        m_callback(m_inputBuffer.data(), m_outputBuffer.data(), m_bufferSize);
    }

    for (int i = 0; i < m_bufferSize; ++i) {
        float outL = m_outputBuffer[static_cast<size_t>(i) * 2];
        float outR = m_outputBuffer[static_cast<size_t>(i) * 2 + 1];
        writeAsioSample(m_asio->bufferInfos[2].buffers[doubleBufferIndex], m_asio->outputTypes[0], i, outL);
        writeAsioSample(m_asio->bufferInfos[3].buffers[doubleBufferIndex], m_asio->outputTypes[1], i, outR);
    }

    m_samplesReceived += static_cast<uint64_t>(m_bufferSize);
#else
    (void)doubleBufferIndex;
#endif
}

void AudioEngine::audioThread() {
    // Set thread priority
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    
    uint64_t totalSamples = 0;
    bool loggedFirstCapture = false;
    bool loggedFirstOutput  = false;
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
                
                if (!loggedFirstCapture && peak > 0.001f) {
                    loggedFirstCapture = true;
                    std::cout << "[Audio] First capture with signal: peak=" << peak
                              << " frames=" << numFrames << " ch=" << m_inputChannels << "\n";
                }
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
                        if (!loggedFirstOutput && outputPeak > 0.001f) {
                            loggedFirstOutput = true;
                            std::cout << "[Audio] First WASAPI output with signal: peak=" << outputPeak
                                      << " frames=" << numFrames << " ch=" << m_outputChannels << "\n";
                        }
                    } else {
                        localGetBufferFails++;
                    }
                } else {
                    // FRAMES ARE BEING DROPPED! This will cause crackling!
                    localDroppedFrames += numFrames;
                }
            } else if (FAILED(hr)) {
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
