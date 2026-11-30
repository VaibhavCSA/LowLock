cmake_minimum_required(VERSION 3.22)
# macOS: universal binary (Apple silicon + Intel), macOS 11+
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
project(FenixLowLock VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static runtime: no VC++ redist needed
endif()

include(FetchContent)
# Local builds can point at existing checkouts with
#   -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/JUCE -DFETCHCONTENT_SOURCE_DIR_CLAPJUCE=/path/clap-juce-extensions
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW ON)
FetchContent_Declare(clapjuce GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git GIT_TAG main GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE clapjuce)

set(LOWLOCK_FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND LOWLOCK_FORMATS AU)
endif()

juce_add_plugin(LowLock
  COMPANY_NAME "FENIX"
  PRODUCT_NAME "FENIX LowLock"
  PLUGIN_MANUFACTURER_CODE Fnix
  PLUGIN_CODE LwLk
  FORMATS ${LOWLOCK_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics
  AU_MAIN_TYPE kAudioUnitType_MusicEffect
  BUNDLE_ID com.fenix.lowlock)

set(LOWLOCK_SOURCES
  Source/Dsp/Analysis.cpp
  Source/Dsp/Engine.cpp
  Source/PluginProcessor.cpp
  Source/Gui/Components.cpp
  Source/PluginEditor.cpp)

target_sources(LowLock PRIVATE ${LOWLOCK_SOURCES})
target_include_directories(LowLock PRIVATE Source)
target_compile_definitions(LowLock PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0 LOWLOCK_VERSION="${PROJECT_VERSION}")
target_link_libraries(LowLock PRIVATE
  juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

clap_juce_extensions_plugin(TARGET LowLock
  CLAP_ID "com.fenix.lowlock"
  CLAP_FEATURES audio-effect mixing utility)

# ---- Test + snapshot harness (DSP unit tests, offline end-to-end run, GUI renders)
juce_add_gui_app(LowLockHarness PRODUCT_NAME "LowLockHarness")
target_sources(LowLockHarness PRIVATE ${LOWLOCK_SOURCES} Tests/Harness.cpp)
target_include_directories(LowLockHarness PRIVATE Source)
target_compile_definitions(LowLockHarness PRIVATE
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0 LOWLOCK_HARNESS=1 LOWLOCK_VERSION="${PROJECT_VERSION}")
target_link_libraries(LowLockHarness PRIVATE
  juce::juce_audio_utils juce::juce_dsp
  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
