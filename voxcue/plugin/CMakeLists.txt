# VoxCue JUCE plugin wrapper (VST3 + Standalone, AU on macOS).
# Configure from the voxcue/ root with -DVOX_BUILD_PLUGIN=ON.
#   -DVOX_JUCE_DIR=<path to a JUCE 8 checkout>   use a local JUCE instead of downloading it.

# The top-level project only enables CXX; JUCE also compiles C (and Objective-C++ on macOS).
enable_language(C)
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

set(VOX_JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (empty = FetchContent JUCE 8.0.4)")

if(VOX_JUCE_DIR)
  add_subdirectory("${VOX_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(VOX_FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND VOX_FORMATS AU)
endif()

# Built as an audio EFFECT with MIDI output (see docs/fl-studio-setup.md for the reasoning):
# FL Studio puts it in a mixer insert where the microphone already arrives, and the FL plugin
# wrapper forwards its MIDI to any instrument via "MIDI output port".
juce_add_plugin(VoxCue
  PRODUCT_NAME              "VoxCue"
  COMPANY_NAME              "VoxCue"
  BUNDLE_ID                 "com.voxcue.voxcue"
  PLUGIN_MANUFACTURER_CODE  Vxcu
  PLUGIN_CODE               Vxcq
  FORMATS                   ${VOX_FORMATS}
  IS_SYNTH                  FALSE
  NEEDS_MIDI_INPUT          FALSE
  NEEDS_MIDI_OUTPUT         TRUE
  IS_MIDI_EFFECT            FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  VST3_CATEGORIES           Fx Analyzer
  AU_MAIN_TYPE              kAudioUnitType_MusicEffect
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "VoxCue listens to your voice to generate MIDI."
  COPY_PLUGIN_AFTER_BUILD   FALSE)

set(VOX_PLUGIN_LOGIC_SOURCES
  Source/LearnContent.cpp
  Source/MidiCapture.cpp
  Source/PluginLogic.cpp
  Source/Profiles.cpp
  Source/PreviewSynth.cpp)

target_sources(VoxCue PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp
  Source/CaptureView.cpp
  ${VOX_PLUGIN_LOGIC_SOURCES})

target_compile_definitions(VoxCue PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  # JUCE 8 removed the splash screen entirely; defining JUCE_DISPLAY_SPLASH_SCREEN only
  # triggers a "flag is ignored" compiler warning, so it is intentionally NOT set.
)

target_link_libraries(VoxCue
  PRIVATE
    voxcore
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_basics
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# Headless tests for the plugin-side logic (capture clean-up / key suggestion / MIDI export,
# profiles, preview synth, parameter migration / key / chord / calibration helpers). Only needs juce_core + juce_audio_basics, no GUI or audio device.
option(VOX_BUILD_PLUGIN_TESTS "Build the plugin-logic test executable" ON)
if(VOX_BUILD_PLUGIN_TESTS)
  juce_add_console_app(VoxCuePluginTests PRODUCT_NAME "VoxCuePluginTests")
  target_sources(VoxCuePluginTests PRIVATE tests/PluginLogicTests.cpp ${VOX_PLUGIN_LOGIC_SOURCES})
  target_include_directories(VoxCuePluginTests PRIVATE Source)
  target_compile_definitions(VoxCuePluginTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
                             JUCE_STANDALONE_APPLICATION=1)
  target_link_libraries(VoxCuePluginTests
    PRIVATE
      voxcore
      juce::juce_core
      juce::juce_audio_basics
    PUBLIC
      juce::juce_recommended_config_flags
      juce::juce_recommended_warning_flags)
  if(COMMAND add_test)
    add_test(NAME plugin_logic COMMAND VoxCuePluginTests)
  endif()
endif()
