cmake_minimum_required(VERSION 3.22)

project(nGate VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NGATE_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NGATE_BUILD_ANALYSIS "Build the nGate offline DSP analysis harness" ON)
option(NGATE_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NGATE_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NGATE_PLUGIN_FORMATS AU)
endif()

if(NGATE_FETCH_JUCE)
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

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions" "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
endif()

juce_add_plugin(nGate
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.ngate
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nGt1
  FORMATS ${NGATE_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NGATE_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nGate"
  VST3_CATEGORIES "Fx" "Dynamics"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nGate)

target_sources(nGate PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NGateProcessor.cpp
  Source/NGateProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nGate
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nGate
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nGate
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nGate
    CLAP_ID "com.nbundleaudio.ngate"
    CLAP_FEATURES audio-effect gate expander dynamics
  )
endif()

if(NGATE_BUILD_ANALYSIS)
  juce_add_console_app(nGateAnalysis
    PRODUCT_NAME "nGateAnalysis"
  )

  target_sources(nGateAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NGateProcessor.cpp
    Source/NGateProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nGateAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nGateAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nGateAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
