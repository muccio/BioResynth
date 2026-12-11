cmake_minimum_required(VERSION 3.22)

if(APPLE AND NOT DEFINED CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build architectures for macOS" FORCE)
endif()

project(BioResynth VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

set(BIORESYNTH_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND BIORESYNTH_FORMATS AU)
endif()

juce_add_plugin(BioResynth
    COMPANY_NAME "BioResynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "BioResynth captures 3-second audio samples for bioacoustic resynthesis."
    PLUGIN_MANUFACTURER_CODE Brsn
    PLUGIN_CODE Brsy
    FORMATS ${BIORESYNTH_FORMATS}
    PRODUCT_NAME "BioResynth"
)

target_sources(BioResynth
    PRIVATE
        src/AnalysisData.h
        src/AudioAnalyzer.h
        src/AudioAnalyzer.cpp
        src/BioSynthEngine.h
        src/PluginProcessor.h
        src/PluginProcessor.cpp
        src/PluginEditor.h
        src/PluginEditor.cpp
)

if(TARGET BioResynth_Standalone)
    target_compile_definitions(BioResynth_Standalone
        PRIVATE
            JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    )
    target_sources(BioResynth_Standalone
        PRIVATE
            src/StandaloneApp.cpp
    )
    target_link_libraries(BioResynth_Standalone
        PRIVATE
            juce::juce_audio_utils
    )
endif()

target_compile_definitions(BioResynth
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(BioResynth
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
