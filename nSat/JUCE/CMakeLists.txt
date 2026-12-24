cmake_minimum_required(VERSION 3.22)

project(nSat_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NSAT_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NSAT_BUILD_ANALYSIS "Build the nSat offline DSP analysis harness" ON)
option(NSAT_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NSAT_PLUGIN_FORMATS VST3)

if(APPLE)
  list(APPEND NSAT_PLUGIN_FORMATS AU)
endif()

if(NSAT_FETCH_JUCE)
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

juce_add_plugin(nSat
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nsat
  PLUGIN_MANUFACTURER_CODE NSAT
  PLUGIN_CODE nSt2
  FORMATS ${NSAT_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NSAT_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nSat"
  VST3_CATEGORIES "Fx" "Distortion"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nSat)

target_sources(nSat PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NSatProcessor.cpp
  Source/NSatProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nSat
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nSat
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nSat
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nSat
    CLAP_ID "com.nbundleaudio.nsat"
    CLAP_FEATURES audio-effect saturator distortion
  )
endif()

if(NSAT_BUILD_ANALYSIS)
  juce_add_console_app(nSatAnalysis
    PRODUCT_NAME "nSatAnalysis"
  )

  target_sources(nSatAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NSatProcessor.cpp
    Source/NSatProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nSatAnalysis PRIVATE Source "${CMAKE_CURRENT_SOURCE_DIR}/../../Common")

  target_compile_definitions(nSatAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nSatAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
