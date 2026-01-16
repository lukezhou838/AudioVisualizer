cmake_minimum_required(VERSION 3.22)
project(AudioVisualizerVST VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE path - adjust if needed
set(JUCE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/JUCE")

# Add JUCE
add_subdirectory(${JUCE_PATH} JUCE)

# Spout SDK path
set(SPOUT_SDK_PATH "${CMAKE_CURRENT_SOURCE_DIR}/SpoutSDK")

# Plugin target
juce_add_plugin(AudioVisualizerVST
    COMPANY_NAME "AudioVisualizer"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    PLUGIN_MANUFACTURER_CODE Avst
    PLUGIN_CODE Avst
    FORMATS VST3 Standalone
    PRODUCT_NAME "Audio Visualizer"
)

# Spout source files (compiled into the plugin)
set(SPOUT_SOURCES
    ${SPOUT_SDK_PATH}/include/Spout.cpp
    ${SPOUT_SDK_PATH}/include/SpoutCopy.cpp
    ${SPOUT_SDK_PATH}/include/SpoutDirectX.cpp
    ${SPOUT_SDK_PATH}/include/SpoutDX.cpp
    ${SPOUT_SDK_PATH}/include/SpoutFrameCount.cpp
    ${SPOUT_SDK_PATH}/include/SpoutGL.cpp
    ${SPOUT_SDK_PATH}/include/SpoutGLextensions.cpp
    ${SPOUT_SDK_PATH}/include/SpoutReceiver.cpp
    ${SPOUT_SDK_PATH}/include/SpoutSender.cpp
    ${SPOUT_SDK_PATH}/include/SpoutSenderNames.cpp
    ${SPOUT_SDK_PATH}/include/SpoutSharedMemory.cpp
    ${SPOUT_SDK_PATH}/include/SpoutUtils.cpp
)

# Source files
target_sources(AudioVisualizerVST
    PRIVATE
        src/PluginProcessor.cpp
        src/PluginProcessor.h
        src/PluginEditor.cpp
        src/PluginEditor.h
        src/SpectralProcessor.cpp
        src/SpectralProcessor.h
        src/SpoutBridge.cpp
        src/SpoutBridge.h
        src/HSVEncoder.cpp
        src/HSVEncoder.h
        ${SPOUT_SOURCES}
)

# Include directories
target_include_directories(AudioVisualizerVST
    PRIVATE
        ${SPOUT_SDK_PATH}/include
)

# Link libraries
target_link_libraries(AudioVisualizerVST
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Windows libraries for Spout
target_link_libraries(AudioVisualizerVST
    PRIVATE
        opengl32
        d3d11
        dxgi
        Shlwapi
)

# Compile definitions
target_compile_definitions(AudioVisualizerVST
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        SPOUT_BUILD_DLL=0
)
