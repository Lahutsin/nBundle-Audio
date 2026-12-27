cmake_minimum_required(VERSION 3.22)

project(nMBComp VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NMBCOMP_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NMBCOMP_BUILD_ANALYSIS "Build the nMBComp offline DSP analysis harness" ON)
option(NMBCOMP_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NMBCOMP_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NMBCOMP_PLUGIN_FORMATS AU)
endif()

if(NMBCOMP_FETCH_JUCE)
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

juce_add_plugin(nMBComp
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nmbcomp
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nMb1
  FORMATS ${NMBCOMP_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NMBCOMP_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nMBComp"
  VST3_CATEGORIES "Fx" "Dynamics"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nMBComp)

target_sources(nMBComp PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NMBCompProcessor.cpp
  Source/NMBCompProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nMBComp
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nMBComp
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nMBComp
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nMBComp
    CLAP_ID "com.nbundleaudio.nmbcomp"
    CLAP_FEATURES audio-effect compressor dynamics mastering
  )
endif()

if(NMBCOMP_BUILD_ANALYSIS)
  juce_add_console_app(nMBCompAnalysis
    PRODUCT_NAME "nMBCompAnalysis"
  )

  target_sources(nMBCompAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NMBCompProcessor.cpp
    Source/NMBCompProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nMBCompAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nMBCompAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nMBCompAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
