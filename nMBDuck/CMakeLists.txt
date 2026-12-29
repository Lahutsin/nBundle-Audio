cmake_minimum_required(VERSION 3.22)

project(nMBDuck VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NMBDUCK_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NMBDUCK_BUILD_ANALYSIS "Build the nMBDuck offline DSP analysis harness" ON)
option(NMBDUCK_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NMBDUCK_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NMBDUCK_PLUGIN_FORMATS AU)
endif()

if(NMBDUCK_FETCH_JUCE)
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

juce_add_plugin(nMBDuck
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nmbduck
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nMbD
  FORMATS ${NMBDUCK_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NMBDUCK_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nMBDuck"
  VST3_CATEGORIES "Fx" "Dynamics"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nMBDuck)

target_sources(nMBDuck PRIVATE
  Source/Parameters.h
  Source/DuckCurve.h
  Source/DuckCurve.cpp
  Source/NMBDuckProcessor.h
  Source/NMBDuckProcessor.cpp
  Source/PresetLibrary.h
  Source/PluginProcessor.h
  Source/PluginProcessor.cpp
  Source/PluginEditor.h
  Source/PluginEditor.cpp
)

target_compile_definitions(nMBDuck
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nMBDuck
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nMBDuck
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nMBDuck
    CLAP_ID "com.nbundleaudio.nmbduck"
    CLAP_FEATURES audio-effect dynamics utility
  )
endif()

if(NMBDUCK_BUILD_ANALYSIS)
  juce_add_console_app(nMBDuckAnalysis
    PRODUCT_NAME "nMBDuckAnalysis"
  )

  target_sources(nMBDuckAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/DuckCurve.h
    Source/DuckCurve.cpp
    Source/NMBDuckProcessor.h
    Source/NMBDuckProcessor.cpp
    Source/PresetLibrary.h
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
  )

  target_include_directories(nMBDuckAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nMBDuckAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nMBDuckAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
