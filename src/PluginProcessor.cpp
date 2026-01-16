#include "PluginProcessor.h"
#include "PluginEditor.h"

AudioVisualizerVSTProcessor::AudioVisualizerVSTProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, juce::Identifier("AudioVisualizerVST"), createParameterLayout())
{
    // Initialize CSV logger
    Logger::getInstance().initialize();
    LOG_INFO(INIT, "AudioVisualizerVST plugin constructed");
    
    // Get parameter pointers for real-time access
    imageSize = parameters.getRawParameterValue("imageSize");
    hopSize = parameters.getRawParameterValue("hopSize");
    bypass = parameters.getRawParameterValue("bypass");
    dryWet = parameters.getRawParameterValue("dryWet");
    
    // Add parameter listeners for image size and hop size changes
    parameters.addParameterListener("imageSize", this);
    parameters.addParameterListener("hopSize", this);
    
    lastFrameTime = std::chrono::steady_clock::now();
}

AudioVisualizerVSTProcessor::~AudioVisualizerVSTProcessor()
{
    LOG_INFO(SHUTDOWN, "AudioVisualizerVST plugin destructor");
    parameters.removeParameterListener("imageSize", this);
    parameters.removeParameterListener("hopSize", this);
    spoutBridge.shutdown();
    Logger::getInstance().shutdown();
}

juce::AudioProcessorValueTreeState::ParameterLayout AudioVisualizerVSTProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    
    // Image size (64, 128, 256, 512, 1024)
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "imageSize", "Image Size",
        juce::StringArray{"64", "128", "256", "512", "1024"},
        0  // Default: 64 (least resource intensive)
    ));
    
    // Hop size (256, 512, 1024, 2048, 4096)
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        "hopSize", "Hop Size",
        juce::StringArray{"256", "512", "1024", "2048", "4096"},
        4  // Default: 4096 (least resource intensive - fewer frames)
    ));
    
    // Bypass (default ON - user must enable processing)
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "bypass", "Bypass", true
    ));
    
    // Dry/Wet mix
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "dryWet", "Dry/Wet",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f),
        1.0f  // Default: 100% wet
    ));
    
    return { params.begin(), params.end() };
}

void AudioVisualizerVSTProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    currentBlockSize = samplesPerBlock;
    
    Logger::getInstance().log(Logger::Level::INFO, Logger::Category::AUDIO,
        "prepareToPlay called", currentImageSize, currentHopSize, sampleRate,
        0, 0, -1, -1, 0, samplesPerBlock);
    
    reinitializeProcessing();
}

void AudioVisualizerVSTProcessor::reinitializeProcessing()
{
    // Get current parameter values
    int imgSizeIndex = static_cast<int>(*imageSize);
    int hopSizeIndex = static_cast<int>(*hopSize);
    
    static const int imageSizes[] = {64, 128, 256, 512, 1024};
    static const int hopSizes[] = {256, 512, 1024, 2048, 4096};
    
    // Bounds check indices
    if (imgSizeIndex < 0 || imgSizeIndex >= 5)
    {
        LOG_ERROR(PARAM, "Invalid imageSize index: " + std::to_string(imgSizeIndex) + " - defaulting to 256");
        imgSizeIndex = 2; // Default to 256
    }
    if (hopSizeIndex < 0 || hopSizeIndex >= 5)
    {
        LOG_ERROR(PARAM, "Invalid hopSize index: " + std::to_string(hopSizeIndex) + " - defaulting to 1024");
        hopSizeIndex = 2; // Default to 1024
    }
    
    int imgSize = imageSizes[imgSizeIndex];
    int hop = hopSizes[hopSizeIndex];
    
    // Force reinitialization on first call or if values changed
    bool isFirstInit = (currentImageSize == 256 && currentHopSize == 1024 && !spoutBridge.isConnected());
    bool valuesChanged = (imgSize != currentImageSize || hop != currentHopSize);
    
    Logger::getInstance().log(Logger::Level::INFO, Logger::Category::PARAM,
        "reinitializeProcessing: new=" + std::to_string(imgSize) + "x" + std::to_string(imgSize) + 
        " hop=" + std::to_string(hop) + " prev=" + std::to_string(currentImageSize) + "/" + std::to_string(currentHopSize) +
        " firstInit=" + std::to_string(isFirstInit) + " changed=" + std::to_string(valuesChanged),
        imgSize, hop, currentSampleRate);
    
    // Initialize if first time or values actually changed
    if (isFirstInit || valuesChanged)
    {
        currentImageSize = imgSize;
        currentHopSize = hop;
        
        try
        {
            LOG_INFO(INIT, "Initializing spectral processor...");
            spectralProcessor.prepare(currentSampleRate, currentBlockSize, imgSize, hop);
            
            size_t expectedPixels = static_cast<size_t>(imgSize) * static_cast<size_t>(imgSize) * 4;
            Logger::getInstance().log(Logger::Level::INFO, Logger::Category::INIT,
                "Spectral processor ready", imgSize, hop, currentSampleRate,
                0, 0, -1, -1, expectedPixels, imgSize * 2);  // FFT size = 2 * imageSize typically
            
            // Don't initialize Spout here - defer to first processBlock
            // This avoids threading issues in some hosts
            spoutNeedsInit = true;
            LOG_INFO(INIT, "Spout will be initialized on first audio callback");
        }
        catch (const std::exception& e)
        {
            LOG_ERROR(INIT, std::string("Exception during initialization: ") + e.what());
        }
        catch (...)
        {
            LOG_ERROR(INIT, "Unknown exception during initialization");
        }
    }
    else
    {
        LOG_DEBUG(PARAM, "No change in settings, skipping reinit");
    }
    
    needsReinit = false;
}

void AudioVisualizerVSTProcessor::parameterChanged(const juce::String& parameterID, float newValue)
{
    Logger::getInstance().log(Logger::Level::INFO, Logger::Category::PARAM,
        "Parameter changed: " + parameterID.toStdString() + " = " + std::to_string(newValue),
        currentImageSize, currentHopSize, currentSampleRate);
    
    if (parameterID == "imageSize" || parameterID == "hopSize")
    {
        // Flag for reinitialization - will be picked up in processBlock
        needsReinit = true;
    }
}

void AudioVisualizerVSTProcessor::releaseResources()
{
    LOG_INFO(SHUTDOWN, "releaseResources called");
    spoutBridge.shutdown();
}

bool AudioVisualizerVSTProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    // Support stereo only
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    
    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    
    return true;
}

void AudioVisualizerVSTProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                                juce::MidiBuffer& /*midiMessages*/)
{
    juce::ScopedNoDenormals noDenormals;
    
    // Check bypass FIRST - if bypassed, do nothing (no Spout init, no processing)
    if (*bypass > 0.5f)
        return;
    
    auto processStart = std::chrono::steady_clock::now();
    
    // Lazy Spout initialization - only when bypass is OFF (user enabled processing)
    if (spoutNeedsInit.load())
    {
        spoutNeedsInit = false;
        try
        {
            // Use currentImageSize which was set during reinitializeProcessing()
            int imgSize = currentImageSize;
            LOG_INFO(INIT, "Deferred Spout initialization starting with size " + std::to_string(imgSize));
            bool spoutOk = spoutBridge.initialize(imgSize, imgSize, "AudioVisualizer", "AudioVisualizerReturn");
            
            size_t expectedPixels = static_cast<size_t>(imgSize) * static_cast<size_t>(imgSize) * 4;
            Logger::getInstance().log(Logger::Level::INFO, Logger::Category::SPOUT,
                "Spout initialization " + std::string(spoutOk ? "succeeded" : "FAILED"),
                imgSize, currentHopSize, currentSampleRate, 0, 0, spoutOk ? 1 : 0, -1, expectedPixels);
        }
        catch (const std::exception& e)
        {
            LOG_ERROR(SPOUT, std::string("Exception during Spout init: ") + e.what());
        }
        catch (...)
        {
            LOG_ERROR(SPOUT, "Unknown exception during Spout init");
        }
    }
    
    // Check if we need to reinitialize (parameter changed)
    if (needsReinit.load())
    {
        reinitializeProcessing();
    }
    
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    
    // Get dry/wet mix
    const float wetAmount = *dryWet;
    const float dryAmount = 1.0f - wetAmount;
    
    // Store dry signal if mixing
    juce::AudioBuffer<float> dryBuffer;
    if (dryAmount > 0.0f)
    {
        dryBuffer.makeCopyOf(buffer);
    }
    
    // Get pointers to audio data
    const float* leftIn = buffer.getReadPointer(0);
    const float* rightIn = numChannels > 1 ? buffer.getReadPointer(1) : leftIn;
    float* leftOut = buffer.getWritePointer(0);
    float* rightOut = numChannels > 1 ? buffer.getWritePointer(1) : leftOut;
    
    // Process through spectral processor
    // This accumulates samples and produces frames when ready
    for (int i = 0; i < numSamples; ++i)
    {
        // Add sample to spectral processor
        spectralProcessor.pushSample(leftIn[i], rightIn[i]);
        
        // Check if a new frame is ready
        if (spectralProcessor.isFrameReady())
        {
            auto frameStart = std::chrono::steady_clock::now();
            
            // Get the spectral frame
            currentFrame = spectralProcessor.getFrame();
            frameCount++;
            
            // Send to TouchDesigner via Spout
            bool sendOk = false;
            bool receiveOk = false;
            
            if (spoutBridge.isConnected())
            {
                sendOk = spoutBridge.sendFrame(currentFrame);
                
                // Receive processed frame from TouchDesigner
                SpectralFrame processedFrame;
                receiveOk = spoutBridge.receiveFrame(processedFrame);
                if (receiveOk)
                {
                    // Use processed frame for reconstruction
                    spectralProcessor.setProcessedFrame(processedFrame);
                }
                else
                {
                    // No processed frame received, use original (passthrough)
                    spectralProcessor.setProcessedFrame(currentFrame);
                }
            }
            else
            {
                // Spout not connected, passthrough
                spectralProcessor.setProcessedFrame(currentFrame);
            }
            
            auto frameEnd = std::chrono::steady_clock::now();
            lastProcessingTimeUs = std::chrono::duration_cast<std::chrono::microseconds>(
                frameEnd - frameStart).count();
            
            // Log every 100th frame for performance monitoring
            if (frameCount % 100 == 0)
            {
                Logger::getInstance().log(Logger::Level::DEBUG, Logger::Category::PERF,
                    "Frame " + std::to_string(frameCount),
                    currentImageSize, currentHopSize, currentSampleRate,
                    frameCount, lastProcessingTimeUs, sendOk ? 1 : 0, receiveOk ? 1 : 0,
                    currentFrame.pixels.size(), currentImageSize * 2);
            }
        }
        
        // Get reconstructed output sample
        float outL, outR;
        spectralProcessor.popSample(outL, outR);
        
        leftOut[i] = outL;
        if (numChannels > 1)
            rightOut[i] = outR;
    }
    
    // Apply dry/wet mix
    if (dryAmount > 0.0f)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* wet = buffer.getWritePointer(ch);
            const float* dry = dryBuffer.getReadPointer(ch);
            
            for (int i = 0; i < numSamples; ++i)
            {
                wet[i] = wet[i] * wetAmount + dry[i] * dryAmount;
            }
        }
    }
}

juce::AudioProcessorEditor* AudioVisualizerVSTProcessor::createEditor()
{
    return new AudioVisualizerVSTEditor(*this);
}

void AudioVisualizerVSTProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void AudioVisualizerVSTProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(parameters.state.getType()))
    {
        parameters.replaceState(juce::ValueTree::fromXml(*xml));
        LOG_INFO(INIT, "State restored from saved data");
    }
}

// Plugin instantiation
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AudioVisualizerVSTProcessor();
}
