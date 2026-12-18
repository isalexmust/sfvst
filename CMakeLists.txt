cmake_minimum_required(VERSION 3.22)
project(ShiftForge VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.18-security
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

set(SF_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND SF_FORMATS AU)
endif()

option(SF_COPY_AFTER_BUILD "Copy the plugin into your system plugin folder after building" OFF)

juce_add_plugin(ShiftForge
    COMPANY_NAME "ShiftForge"
    PLUGIN_MANUFACTURER_CODE Sfrg
    PLUGIN_CODE Sft1
    FORMATS ${SF_FORMATS}
    PRODUCT_NAME "ShiftForge"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD ${SF_COPY_AFTER_BUILD}
    VST3_CATEGORIES Fx Pitch\ Shift Modulation)

target_sources(ShiftForge PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/UiComponents.h
    Source/Dsp.h)

target_compile_definitions(ShiftForge PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(ShiftForge
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Standalone offline DSP test (no JUCE needed):  cmake --build . --target sf_dsp_test
add_executable(sf_dsp_test Tests/dsp_test.cpp Source/Dsp.h)
set_target_properties(sf_dsp_test PROPERTIES EXCLUDE_FROM_ALL TRUE)

# Processor-level test (loads the real ShiftForgeProcessor offline):  cmake --build . --target sf_processor_test
add_executable(sf_processor_test Tests/processor_test.cpp)
set_target_properties(sf_processor_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_link_libraries(sf_processor_test PRIVATE ShiftForge juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
target_compile_definitions(sf_processor_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=0 JUCE_MODAL_LOOPS_PERMITTED=1)
