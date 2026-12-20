cmake_minimum_required(VERSION 3.22)
project(Leviathan VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")

# JUCE is fetched at configure time. To use a local checkout instead:
#   cmake -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(LEVIATHAN_FORMATS VST3 AU Standalone)
else()
    set(LEVIATHAN_FORMATS VST3 Standalone)
endif()

juce_add_plugin(Leviathan
    PRODUCT_NAME "Leviathan"
    COMPANY_NAME "Leviathan Audio"
    BUNDLE_ID "com.leviathanaudio.leviathan"
    PLUGIN_MANUFACTURER_CODE Lvth
    PLUGIN_CODE Lvt1
    FORMATS ${LEVIATHAN_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_Effect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Leviathan needs audio input to process your guitar."
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Leviathan PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(Leviathan PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Leviathan
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# Headless smoke test: runs audio through every preset and can render the UI to PNG.
option(LEVIATHAN_BUILD_TESTS "Build the smoke test" ON)
if(LEVIATHAN_BUILD_TESTS)
    juce_add_console_app(LeviathanSmokeTest PRODUCT_NAME "LeviathanSmokeTest")
    target_sources(LeviathanSmokeTest PRIVATE Tests/SmokeTest.cpp)
    target_include_directories(LeviathanSmokeTest PRIVATE Source)
    target_link_libraries(LeviathanSmokeTest PRIVATE Leviathan juce::juce_audio_utils juce::juce_dsp)
    enable_testing()
    add_test(NAME smoke COMMAND LeviathanSmokeTest)
endif()
