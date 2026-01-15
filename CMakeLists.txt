cmake_minimum_required(VERSION 3.16)
project(AudioVisualizer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# GUI Application
add_executable(AudioVisualizer WIN32
    src/main.cpp
    src/app.cpp
)

target_include_directories(AudioVisualizer PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(AudioVisualizer PRIVATE NOMINMAX _USE_MATH_DEFINES)
target_link_libraries(AudioVisualizer PRIVATE comdlg32 shell32 ole32)

# CLI Application
add_executable(AudioVisualizerCLI
    src/main_cli.cpp
)

target_include_directories(AudioVisualizerCLI PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(AudioVisualizerCLI PRIVATE NOMINMAX _USE_MATH_DEFINES)
