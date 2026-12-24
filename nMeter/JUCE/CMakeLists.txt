cmake_minimum_required(VERSION 3.22)

project(nMeter_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NMETER_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NMETER_BUILD_ANALYSIS "Build the nMeter offline DSP analysis harness" ON)
option(NMETER_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NMETER_PLUGIN_FORMATS VST3)

if(APPLE)
  list(APPEND NMETER_PLUGIN_FORMATS AU)
endif()

if(NMETER_FETCH_JUCE)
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

juce_add_plugin(nMeter
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nmeter
  PLUGIN_MANUFACTURER_CODE NMTR
  PLUGIN_CODE nMt1
  FORMATS ${NMETER_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NMETER_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nMeter"
  VST3_CATEGORIES "Fx" "Analyzer"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nMeter)

target_sources(nMeter PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NMeterProcessor.cpp
  Source/NMeterProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nMeter
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nMeter
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nMeter
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nMeter
    CLAP_ID "com.nbundleaudio.nmeter"
    CLAP_FEATURES audio-effect analyzer utility
  )
endif()

if(NMETER_BUILD_ANALYSIS)
  juce_add_console_app(nMeterAnalysis
    PRODUCT_NAME "nMeterAnalysis"
  )

  target_sources(nMeterAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NMeterProcessor.cpp
    Source/NMeterProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nMeterAnalysis PRIVATE Source "${CMAKE_CURRENT_SOURCE_DIR}/../../Common")

  target_compile_definitions(nMeterAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nMeterAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_audio_formats
      juce::juce_dsp
  )
endif()
