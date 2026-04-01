cmake_minimum_required(VERSION 3.22)
# Explicit CUDA toolkit path for VS generator — avoids "No CUDA toolset found" on first configure
if(NOT DEFINED CMAKE_CUDA_COMPILER)
    set(CMAKE_CUDA_COMPILER "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.0/bin/nvcc.exe")
endif()
project(AVA-10-3 LANGUAGES C CXX CUDA)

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
    src/PhaseVocoderGPU.cu
    src/MultiResolutionFFT.cpp
    src/AudioFilePlayer.cpp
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

set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME "AVA 10.3"
)

# Include directories
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/glfw/include
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/glad/include
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/imgui
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/imgui/backends
    ${CMAKE_CURRENT_SOURCE_DIR}/deps/SpoutSDK
    ${CUDAToolkit_INCLUDE_DIRS}
    C:/Users/HAL/vcpkg/installed/x64-windows/include
)

set(ASIO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/asio/ASIOSDK")
if(EXISTS "${ASIO_DIR}/common/asio.h")
    target_include_directories(${PROJECT_NAME} PRIVATE
        ${ASIO_DIR}/common
        ${ASIO_DIR}/host
        ${ASIO_DIR}/host/pc
    )
    target_sources(${PROJECT_NAME} PRIVATE
        ${ASIO_DIR}/common/asio.cpp
        ${ASIO_DIR}/host/asiodrivers.cpp
        ${ASIO_DIR}/host/pc/asiolist.cpp
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE HAVE_ASIO=1)
    message(STATUS "ASIO SDK found - ASIO backend enabled")
else()
    target_compile_definitions(${PROJECT_NAME} PRIVATE HAVE_ASIO=0)
    message(WARNING "ASIO SDK not found at deps/asio/ASIOSDK - ASIO backend disabled. Download from https://www.steinberg.net/asiosdk")
endif()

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
    advapi32
    comdlg32
    C:/Users/HAL/vcpkg/installed/x64-windows/lib/sndfile.lib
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

# Copy sndfile.dll and all its codec dependencies — one COMMAND per DLL for reliability
set(VCPKG_BIN "C:/Users/HAL/vcpkg/installed/x64-windows/bin")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/sndfile.dll"    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/sndfile.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/FLAC.dll"       "$<TARGET_FILE_DIR:${PROJECT_NAME}>/FLAC.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/libmp3lame.dll" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/libmp3lame.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/mpg123.dll"     "$<TARGET_FILE_DIR:${PROJECT_NAME}>/mpg123.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/ogg.dll"        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/ogg.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/opus.dll"       "$<TARGET_FILE_DIR:${PROJECT_NAME}>/opus.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/vorbis.dll"     "$<TARGET_FILE_DIR:${PROJECT_NAME}>/vorbis.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/vorbisenc.dll"  "$<TARGET_FILE_DIR:${PROJECT_NAME}>/vorbisenc.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/vorbisfile.dll" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/vorbisfile.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/out123.dll"     "$<TARGET_FILE_DIR:${PROJECT_NAME}>/out123.dll")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VCPKG_BIN}/syn123.dll"     "$<TARGET_FILE_DIR:${PROJECT_NAME}>/syn123.dll")

# Copy required CUDA runtime DLLs
foreach(_dll cufft64_12.dll cudart64_13.dll)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.0/bin/x64/${_dll}"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
    )
endforeach()

# Install
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)

# ============================================================================
# Independent GPU decode test executable
# Tests the actual additive synthesis path (not the internal IFFT path)
# ============================================================================
set(GPU_TEST_SOURCES
    src/testing/gpu_decode_test.cpp
    src/testing/TestSignalGenerator.cpp
    src/testing/QualityMetrics.cpp
    src/SpectralProcessor.cu
    src/HSVEncoder.cpp
    src/WavWriter.cpp
    src/PhaseVocoder.cpp
    src/PhaseVocoderGPU.cu
    src/MultiResolutionFFT.cpp
)

add_executable(gpu_decode_test ${GPU_TEST_SOURCES})

target_include_directories(gpu_decode_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CUDAToolkit_INCLUDE_DIRS}
    C:/Users/HAL/vcpkg/installed/x64-windows/include
)

target_link_libraries(gpu_decode_test PRIVATE
    CUDA::cudart
    CUDA::cufft
    C:/Users/HAL/vcpkg/installed/x64-windows/lib/sndfile.lib
)

set_target_properties(gpu_decode_test PROPERTIES
    CUDA_SEPARABLE_COMPILATION ON
    CUDA_RESOLVE_DEVICE_SYMBOLS ON
)
