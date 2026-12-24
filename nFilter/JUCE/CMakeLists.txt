cmake_minimum_required(VERSION 3.22)

project(nFilter_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NFILTER_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NFILTER_BUILD_ANALYSIS "Build the nFilter offline DSP analysis harness" ON)
option(NFILTER_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NFILTER_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NFILTER_PLUGIN_FORMATS AU)
endif()

if(NFILTER_FETCH_JUCE)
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

juce_add_plugin(nFilter
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nfilter
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nFl1
  FORMATS ${NFILTER_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NFILTER_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nFilter"
  VST3_CATEGORIES "Fx" "Filter"
  AU_MAIN_TYPE kAudioUnitType_MusicEffect
)

juce_generate_juce_header(nFilter)

target_sources(nFilter PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NFilterProcessor.cpp
  Source/NFilterProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nFilter
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nFilter
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nFilter
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nFilter
    CLAP_ID "com.nbundleaudio.nfilter"
    CLAP_FEATURES audio-effect filter modulation
  )
endif()

if(NFILTER_BUILD_ANALYSIS)
  juce_add_console_app(nFilterAnalysis
    PRODUCT_NAME "nFilterAnalysis"
  )

  target_sources(nFilterAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NFilterProcessor.cpp
    Source/NFilterProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nFilterAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
  )

  target_compile_definitions(nFilterAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nFilterAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
