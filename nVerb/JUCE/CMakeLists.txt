cmake_minimum_required(VERSION 3.22)

project(nVerb_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NVERB_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NVERB_BUILD_ANALYSIS "Build the nVerb offline DSP analysis harness" ON)
option(NVERB_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NVERB_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NVERB_PLUGIN_FORMATS AU)
endif()

if(NVERB_FETCH_JUCE)
  set(JUCE_GIT_TAG master)
  FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG ${JUCE_GIT_TAG}
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(juce)
else()
  find_package(juce 7 CONFIG REQUIRED)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions" "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
endif()

juce_add_plugin(nVerb
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nverb
  PLUGIN_MANUFACTURER_CODE NVRB
  PLUGIN_CODE nVb1
  FORMATS ${NVERB_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NVERB_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nVerb"
  VST3_CATEGORIES "Fx" "Reverb"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nVerb)

target_sources(nVerb PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NVerbProcessor.cpp
  Source/NVerbProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nVerb
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nVerb
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nVerb
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nVerb
    CLAP_ID "com.nbundleaudio.nverb"
    CLAP_FEATURES audio-effect reverb stereo
  )
endif()

if(NVERB_BUILD_ANALYSIS)
  juce_add_console_app(nVerbAnalysis
    PRODUCT_NAME "nVerbAnalysis"
  )

  target_sources(nVerbAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NVerbProcessor.cpp
    Source/NVerbProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nVerbAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
  )

  target_compile_definitions(nVerbAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nVerbAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
