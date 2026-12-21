# Tempo Match — free BPM + key analyzer plugin
# Formats: AU (Logic Pro on Mac), VST3 + Standalone (everywhere else).
cmake_minimum_required(VERSION 3.22)

# Build a universal binary on macOS (Apple Silicon + Intel in one file),
# so it loads no matter which Mac it lands on. Must be set before project().
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
endif()

project(TempoMatch VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# --- Pull in JUCE (pinned version, downloaded automatically on first configure) ---
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.7
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# --- The plugin itself ---
# "Tempo Match" — named by DEARI$ (2026-12-20). Manufacturer/plugin codes
# kept from the first build so hosts see a stable identity.
juce_add_plugin(TempoMatch
    COMPANY_NAME              "Dearis"
    PLUGIN_MANUFACTURER_CODE  Dris          # 4 chars, at least one capital
    PLUGIN_CODE               Dbkf          # 4 chars, unique per plugin
    BUNDLE_ID                 com.dearis.tempomatch
    FORMATS                   AU VST3 Standalone
    PRODUCT_NAME              "Tempo Match"
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES           "Fx" "Analyzer"
    AU_MAIN_TYPE              kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD   TRUE)         # installs AU/VST3 to the system folders

juce_generate_juce_header(TempoMatch)

target_sources(TempoMatch PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(TempoMatch PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(TempoMatch
    PRIVATE
        juce::juce_audio_utils   # AudioProcessor, plugin wrappers, file formats
        juce::juce_dsp           # FFT + windowing
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
