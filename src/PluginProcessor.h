#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "SpectralProcessor.h"
#include "SpoutBridge.h"
#include "Logger.h"
#include <chrono>

class AudioVisualizerVSTProcessor : public juce::AudioProcessor,
                                     public juce::AudioProcessorValueTreeState::Listener
{
public:
    AudioVisualizerVSTProcessor();
    ~AudioVisualizerVSTProcessor() override;

    // AudioProcessor interface
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    // Editor
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // Program/preset
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    // State
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Parameters
    juce::AudioProcessorValueTreeState& getParameters() { return parameters; }
    
    // Parameter change listener
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    
    // Get current frame for visualization
    const SpectralFrame& getCurrentFrame() const { return currentFrame; }
    
    // Spout status
    bool isSpoutConnected() const { return spoutBridge.isConnected(); }
    juce::String getSpoutStatus() const { return spoutBridge.getStatusString(); }
    
    // Get log file path for display
    juce::String getLogFilePath() const { return Logger::getInstance().getLogPath(); }

private:
    // Parameter setup
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    
    // Reinitialize processing with current parameters
    void reinitializeProcessing();
    
    // Processing components
    SpectralProcessor spectralProcessor;
    SpoutBridge spoutBridge;
    
    // Current spectral frame (for editor visualization)
    SpectralFrame currentFrame;
    
    // Processing state
    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    
    // Track current settings to detect changes
    int currentImageSize = 256;
    int currentHopSize = 1024;
    
    // Flag to trigger reinitialization from audio thread
    std::atomic<bool> needsReinit{false};
    
    // Flag to defer Spout initialization to first processBlock
    std::atomic<bool> spoutNeedsInit{false};
    
    // Parameters
    juce::AudioProcessorValueTreeState parameters;
    
    // Atomic parameters for real-time access
    std::atomic<float>* imageSize = nullptr;
    std::atomic<float>* hopSize = nullptr;
    std::atomic<float>* bypass = nullptr;
    std::atomic<float>* dryWet = nullptr;
    
    // Performance tracking
    uint64_t frameCount = 0;
    std::chrono::steady_clock::time_point lastFrameTime;
    int64_t lastProcessingTimeUs = 0;
    
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioVisualizerVSTProcessor)
};
