cmake_minimum_required(VERSION 3.22)
project(ChordScope VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CHORDSCOPE_BUILD_PLUGIN "Build the VST3 and standalone app (needs JUCE)" ON)

#==============================================================================
# Chord engine: plain C++, no JUCE.

add_library(chordscope_engine STATIC
    engine/src/ChordEngine.cpp
    engine/src/NoteDetector.cpp
    engine/include/chordscope/NoteDetector.h
    engine/include/chordscope/ChordEngine.h)
target_include_directories(chordscope_engine PUBLIC engine/include)
target_compile_features(chordscope_engine PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(chordscope_engine PUBLIC /utf-8)
    target_compile_options(chordscope_engine PRIVATE /W4)
endif()

enable_testing()
add_executable(EngineTests tests/EngineTests.cpp)
target_link_libraries(EngineTests PRIVATE chordscope_engine)
add_test(NAME EngineTests COMMAND EngineTests)

add_executable(DetectorTests tests/DetectorTests.cpp)
target_link_libraries(DetectorTests PRIVATE chordscope_engine)
add_test(NAME DetectorTests COMMAND DetectorTests)

#==============================================================================
# Plugin

if(CHORDSCOPE_BUILD_PLUGIN)
    # Use a local JUCE checkout if there is one, otherwise download it.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE/CMakeLists.txt")
        add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 9.0.7
            GIT_SHALLOW ON)
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_plugin(ChordScope
        COMPANY_NAME "ChordScope"
        PLUGIN_MANUFACTURER_CODE Chsc
        PLUGIN_CODE Chs1
        FORMATS VST3 Standalone
        PRODUCT_NAME "ChordScope"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE          # lets a MIDI track be routed into the effect
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        VST3_CATEGORIES Fx Analyzer
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL FALSE)

    target_sources(ChordScope PRIVATE
        plugin/PluginProcessor.cpp
        plugin/PluginProcessor.h
        plugin/PluginEditor.cpp
        plugin/PluginEditor.h)

    target_compile_definitions(ChordScope PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(ChordScope
        PRIVATE
            chordscope_engine
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
