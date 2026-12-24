cmake_minimum_required(VERSION 3.22)

project(nAmp_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NAMP_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NAMP_BUILD_ANALYSIS "Build the nAmp offline DSP analysis harness" ON)
option(NAMP_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NAMP_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NAMP_PLUGIN_FORMATS AU)
endif()

if(NAMP_FETCH_JUCE)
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
  set(NAMP_HAS_CLAP ON)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions" "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
else()
  set(NAMP_HAS_CLAP OFF)
endif()

juce_add_plugin(nAmp
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.namp
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nAp1
  FORMATS ${NAMP_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NAMP_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nAmp"
  VST3_CATEGORIES "Fx" "Distortion"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nAmp)

target_sources(nAmp PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/PresetLibrary.h
  Source/NAmpProcessor.cpp
  Source/NAmpProcessor.h
)

target_compile_definitions(nAmp
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nAmp
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nAmp
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(NAMP_HAS_CLAP)
  clap_juce_extensions_plugin(TARGET nAmp
    CLAP_ID "com.nbundleaudio.namp"
    CLAP_FEATURES audio-effect distortion guitar
  )
endif()

if(NAMP_BUILD_ANALYSIS)
  juce_add_console_app(nAmpAnalysis
    PRODUCT_NAME "nAmpAnalysis"
  )

  target_sources(nAmpAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/PresetLibrary.h
    Source/NAmpProcessor.cpp
    Source/NAmpProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
  )

  target_include_directories(nAmpAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nAmpAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nAmpAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
