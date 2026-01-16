#include "PluginEditor.h"
#include "Logger.h"
#include <algorithm>

AudioVisualizerVSTEditor::AudioVisualizerVSTEditor(AudioVisualizerVSTProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    // Set editor size - taller to accommodate log area
    setSize(600, 550);
    
    // Title
    titleLabel.setText("Audio Visualizer", juce::dontSendNotification);
    titleLabel.setFont(juce::Font(24.0f, juce::Font::bold));
    titleLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(titleLabel);
    
    // Image Size
    imageSizeLabel.setText("Image Size:", juce::dontSendNotification);
    addAndMakeVisible(imageSizeLabel);
    
    imageSizeCombo.addItemList({"64", "128", "256", "512", "1024"}, 1);
    addAndMakeVisible(imageSizeCombo);
    imageSizeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getParameters(), "imageSize", imageSizeCombo);
    
    // Hop Size
    hopSizeLabel.setText("Hop Size:", juce::dontSendNotification);
    addAndMakeVisible(hopSizeLabel);
    
    hopSizeCombo.addItemList({"256 (172 FPS)", "512 (86 FPS)", "1024 (43 FPS)", "2048 (21 FPS)", "4096 (11 FPS)"}, 1);
    addAndMakeVisible(hopSizeCombo);
    hopSizeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getParameters(), "hopSize", hopSizeCombo);
    
    // Bypass
    bypassButton.setButtonText("Bypass");
    addAndMakeVisible(bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getParameters(), "bypass", bypassButton);
    
    // Dry/Wet
    dryWetLabel.setText("Dry/Wet:", juce::dontSendNotification);
    addAndMakeVisible(dryWetLabel);
    
    dryWetSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    dryWetSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 50, 20);
    addAndMakeVisible(dryWetSlider);
    dryWetAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.getParameters(), "dryWet", dryWetSlider);
    
    // Scrollable Status/Log TextEditor
    statusTextEditor.setMultiLine(true, true);
    statusTextEditor.setReadOnly(true);
    statusTextEditor.setScrollbarsShown(true);
    statusTextEditor.setCaretVisible(false);
    statusTextEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff2d2d2d));
    statusTextEditor.setColour(juce::TextEditor::textColourId, juce::Colours::lightgreen);
    statusTextEditor.setColour(juce::TextEditor::outlineColourId, juce::Colours::grey);
    statusTextEditor.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain));
    statusTextEditor.setText("Audio Visualizer VST - Initializing...\n");
    addAndMakeVisible(statusTextEditor);
    
    // Start timer for UI updates
    startTimerHz(30);
}

AudioVisualizerVSTEditor::~AudioVisualizerVSTEditor()
{
    stopTimer();
}

void AudioVisualizerVSTEditor::paint(juce::Graphics& g)
{
    // Background
    g.fillAll(juce::Colour(0xff1e1e1e));
    
    // Display area background
    g.setColour(juce::Colour(0xff2d2d2d));
    g.fillRect(displayArea);
    
    // Draw spectral frame if available
    const auto& frame = processor.getCurrentFrame();
    if (!frame.pixels.empty() && frame.width > 0 && frame.height > 0)
    {
        // Create image from frame data
        juce::Image img(juce::Image::ARGB, frame.width, frame.height, true);
        
        for (int y = 0; y < frame.height; ++y)
        {
            for (int x = 0; x < frame.width; ++x)
            {
                size_t idx = static_cast<size_t>((y * frame.width + x) * 4);
                if (idx + 3 < frame.pixels.size())
                {
                    // RGBA format - pixels are now FLOAT 0.0-1.0, convert to uint8_t
                    float rf = frame.pixels[idx];
                    float gf = frame.pixels[idx + 1];
                    float bf = frame.pixels[idx + 2];
                    float af = frame.pixels[idx + 3];
                    
                    // Clamp and convert to 0-255
                    uint8_t r = static_cast<uint8_t>(std::clamp(rf * 255.0f, 0.0f, 255.0f));
                    uint8_t g = static_cast<uint8_t>(std::clamp(gf * 255.0f, 0.0f, 255.0f));
                    uint8_t b = static_cast<uint8_t>(std::clamp(bf * 255.0f, 0.0f, 255.0f));
                    uint8_t a = static_cast<uint8_t>(std::clamp(af * 255.0f, 0.0f, 255.0f));
                    
                    img.setPixelAt(x, y, juce::Colour(r, g, b, a));
                }
            }
        }
        
        // Draw scaled to display area
        g.drawImage(img, displayArea.toFloat(),
                    juce::RectanglePlacement::centred);
    }
    else
    {
        // No frame - show placeholder
        g.setColour(juce::Colours::grey);
        g.setFont(14.0f);
        g.drawText("No audio input", displayArea, juce::Justification::centred);
    }
    
    // Border around display
    g.setColour(juce::Colours::grey);
    g.drawRect(displayArea, 1);
}

void AudioVisualizerVSTEditor::resized()
{
    auto bounds = getLocalBounds().reduced(10);
    
    // Title at top
    titleLabel.setBounds(bounds.removeFromTop(30));
    bounds.removeFromTop(10);
    
    // Status/Log area at bottom (much larger now - 150px)
    auto logArea = bounds.removeFromBottom(150);
    statusTextEditor.setBounds(logArea);
    bounds.removeFromBottom(10);
    
    // Controls on the right side
    auto controlsArea = bounds.removeFromRight(200);
    controlsArea.removeFromLeft(10);
    
    // Image Size
    auto row = controlsArea.removeFromTop(25);
    imageSizeLabel.setBounds(row.removeFromLeft(80));
    imageSizeCombo.setBounds(row);
    controlsArea.removeFromTop(5);
    
    // Hop Size
    row = controlsArea.removeFromTop(25);
    hopSizeLabel.setBounds(row.removeFromLeft(80));
    hopSizeCombo.setBounds(row);
    controlsArea.removeFromTop(5);
    
    // Dry/Wet
    row = controlsArea.removeFromTop(25);
    dryWetLabel.setBounds(row.removeFromLeft(80));
    dryWetSlider.setBounds(row);
    controlsArea.removeFromTop(5);
    
    // Bypass
    bypassButton.setBounds(controlsArea.removeFromTop(25));
    
    // Display area takes the rest
    displayArea = bounds.reduced(5);
}

void AudioVisualizerVSTEditor::timerCallback()
{
    updateSpoutStatus();
    repaint(displayArea);
}

void AudioVisualizerVSTEditor::updateSpoutStatus()
{
    juce::String status = processor.getSpoutStatus();
    juce::String logPath = processor.getLogFilePath();
    
    // Build status display
    juce::String fullStatus;
    fullStatus << "=== Status ===\n";
    fullStatus << status << "\n\n";
    fullStatus << "=== CSV Log ===\n";
    fullStatus << logPath << "\n\n";
    fullStatus << "Frames Sent: " << Logger::getInstance().getTotalFramesSent() << "\n";
    fullStatus << "Avg Processing: " << Logger::getInstance().getAvgProcessingTimeUs() << " us\n";
    
    // Only update if changed to avoid flicker
    if (statusTextEditor.getText() != fullStatus)
    {
        statusTextEditor.setText(fullStatus, false);
    }
}
