cmake_minimum_required(VERSION 3.22)

project(nStrip_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NSTRIP_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NSTRIP_ENABLE_TESTS "Build nStrip JUCE tests" OFF)
option(NSTRIP_BUILD_ANALYSIS "Build the nStrip offline DSP analysis harness" ON)
option(NSTRIP_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" ON)

include(FetchContent)

set(NSTRIP_PLUGIN_FORMATS VST3)

if(APPLE)
  list(APPEND NSTRIP_PLUGIN_FORMATS AU)
endif()

if(NSTRIP_FETCH_JUCE)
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

juce_add_plugin(nStrip
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.opensource.nstrip
  PLUGIN_MANUFACTURER_CODE NSTR
  PLUGIN_CODE nSt1
  FORMATS ${NSTRIP_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NSTRIP_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nStrip"
  VST3_CATEGORIES "Fx" "Dynamics" "EQ"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nStrip)

set(NSTRIP_PRIVATE_LIBS
  juce::juce_audio_utils
  juce::juce_dsp
)

target_sources(nStrip PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NStripProcessor.cpp
  Source/NStripProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nStrip
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nStrip
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nStrip
  PRIVATE
    ${NSTRIP_PRIVATE_LIBS}
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nStrip
    CLAP_ID "com.opensource.nstrip"
    CLAP_FEATURES audio-effect equalizer compressor dynamics
  )
endif()

if(NSTRIP_BUILD_ANALYSIS)
  juce_add_console_app(nStripAnalysis
    PRODUCT_NAME "nStripAnalysis"
  )

  target_sources(nStripAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NStripProcessor.cpp
    Source/NStripProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nStripAnalysis PRIVATE Source "${CMAKE_CURRENT_SOURCE_DIR}/../../Common")

  target_compile_definitions(nStripAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nStripAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()

if(NSTRIP_ENABLE_TESTS)
  enable_testing()
endif()
