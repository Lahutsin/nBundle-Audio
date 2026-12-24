cmake_minimum_required(VERSION 3.22)

project(nAlign_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NALIGN_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NALIGN_BUILD_ANALYSIS "Build the nAlign offline DSP analysis harness" ON)
option(NALIGN_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NALIGN_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NALIGN_PLUGIN_FORMATS AU)
endif()

if(NALIGN_FETCH_JUCE)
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

juce_add_plugin(nAlign
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nalign
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nAl1
  FORMATS ${NALIGN_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NALIGN_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nAlign"
  VST3_CATEGORIES "Fx" "Tools"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nAlign)

target_sources(nAlign PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NAlignProcessor.cpp
  Source/NAlignProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nAlign
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nAlign
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nAlign
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nAlign
    CLAP_ID "com.nbundleaudio.nalign"
    CLAP_FEATURES audio-effect utility phase stereo
  )
endif()

if(NALIGN_BUILD_ANALYSIS)
  juce_add_console_app(nAlignAnalysis
    PRODUCT_NAME "nAlignAnalysis"
  )

  target_sources(nAlignAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NAlignProcessor.cpp
    Source/NAlignProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nAlignAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nAlignAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nAlignAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
