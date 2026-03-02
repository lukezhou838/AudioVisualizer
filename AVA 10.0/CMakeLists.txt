cmake_minimum_required(VERSION 3.22)
project(AudioVisualizerRT-Review LANGUAGES C CXX CUDA)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CUDA_STANDARD 17)
set(CMAKE_CUDA_STANDARD_REQUIRED ON)

# CUDA setup
find_package(CUDAToolkit REQUIRED)
set(CMAKE_CUDA_ARCHITECTURES 75 86 89)  # RTX 20xx, 30xx, 40xx

# Find dependencies
find_package(OpenGL REQUIRED)

# Source files
set(SOURCES
    src/main.cpp
    src/Application.cpp
    src/AudioEngine.cpp
    src/SpectralProcessor.cu
    src/HSVEncoder.cpp
    src/SharedMemoryTransport.cpp
    src/SpoutTransport.cpp
    src/VisualDisplay.cpp
    src/ConfigManager.cpp
    src/WavWriter.cpp
    src/PhaseVocoder.cpp
    src/MultiResolutionFFT.cpp
    # Testing infrastructure
    src/testing/TestSignalGenerator.cpp
    src/testing/QualityMetrics.cpp
    src/testing/TestRunner.cpp
    deps/glad/src/gl.c
    # ImGui sources
    deps/imgui/imgui.cpp
    deps/imgui/imgui_draw.cpp
    deps/imgui/imgui_tables.cpp
    deps/imgui/imgui_widgets.cpp
    deps/imgui/backends/imgui_impl_glfw.cpp
    deps/imgui/backends/imgui_impl_opengl3.cpp
)

set(HEADERS
    src/Application.h
    src/AudioEngine.h
    src/SpectralProcessor.h
    src/HSVEncoder.h
    src/SharedMemoryTransport.h
    src/SpoutTransport.h
    src/VisualDisplay.h
    src/ConfigManager.h
    src/RingBuffer.h
    src/Types.h
    src/WavWriter.h
    src/PhaseVocoder.h
    src/MultiResolutionFFT.h
    # Testing infrastructure headers
    src/testing/Types.h
    src/testing/TestSignalGenerator.h
    src/testing/QualityMetrics.h
    src/testing/TestRunner.h
)

# Main executable
add_executable(${PROJECT_NAME} ${SOURCES} ${HEADERS})

# Include directories
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/glfw/include
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/glad/include
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/imgui
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/imgui/backends
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/SpoutSDK
    ${CUDAToolkit_INCLUDE_DIRS}
)

# Link libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
    CUDA::cudart
    CUDA::cufft
    OpenGL::GL
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/glfw/lib-vc2022/glfw3.lib
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/SpoutSDK/SpoutDX.lib
    winmm
    ole32
    avrt
    d3d11
    dxgi
)

# CUDA specific flags
set_target_properties(${PROJECT_NAME} PROPERTIES
    CUDA_SEPARABLE_COMPILATION ON
    CUDA_RESOLVE_DEVICE_SYMBOLS ON
)

# Copy Spout DLL to output
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/deps/SpoutSDK/SpoutDX.dll"
    "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
)

# Install
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)
