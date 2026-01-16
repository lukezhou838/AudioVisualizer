#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class AudioVisualizerVSTEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit AudioVisualizerVSTEditor(AudioVisualizerVSTProcessor&);
    ~AudioVisualizerVSTEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateSpoutStatus();
    
    // Reference to processor
    AudioVisualizerVSTProcessor& processor;
    
    // UI Components
    juce::ComboBox imageSizeCombo;
    juce::ComboBox hopSizeCombo;
    juce::ToggleButton bypassButton;
    juce::Slider dryWetSlider;
    
    juce::Label imageSizeLabel;
    juce::Label hopSizeLabel;
    juce::Label dryWetLabel;
    juce::Label titleLabel;
    
    // Scrollable status/log area
    juce::TextEditor statusTextEditor;
    
    // Parameter attachments
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> imageSizeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> hopSizeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> dryWetAttachment;
    
    // Spectral display area
    juce::Rectangle<int> displayArea;
    
    // Cached frame for display
    std::vector<uint32_t> displayPixels;
    int displaySize = 256;
    
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioVisualizerVSTEditor)
};
