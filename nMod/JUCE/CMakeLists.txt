cmake_minimum_required(VERSION 3.22)

project(nMod_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NMOD_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NMOD_ENABLE_TESTS "Build nMod JUCE tests" OFF)
option(NMOD_BUILD_ANALYSIS "Build the nMod offline DSP analysis harness" ON)
option(NMOD_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NMOD_PLUGIN_FORMATS VST3)

if(APPLE)
  list(APPEND NMOD_PLUGIN_FORMATS AU)
endif()

if(NMOD_FETCH_JUCE)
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

juce_add_plugin(nMod
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nmod
  PLUGIN_MANUFACTURER_CODE NMOD
  PLUGIN_CODE nMd1
  FORMATS ${NMOD_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NMOD_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nMod"
  VST3_CATEGORIES "Fx" "Modulation"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nMod)

set(NMOD_PRIVATE_LIBS
  juce::juce_audio_utils
  juce::juce_dsp
)

target_sources(nMod PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NModProcessor.cpp
  Source/NModProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nMod
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nMod
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nMod
  PRIVATE
    ${NMOD_PRIVATE_LIBS}
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nMod
    CLAP_ID "com.nbundleaudio.nmod"
    CLAP_FEATURES audio-effect modulation chorus flanger phaser
  )
endif()

if(NMOD_BUILD_ANALYSIS)
  juce_add_console_app(nModAnalysis
    PRODUCT_NAME "nModAnalysis"
  )

  target_sources(nModAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NModProcessor.cpp
    Source/NModProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nModAnalysis PRIVATE Source "${CMAKE_CURRENT_SOURCE_DIR}/../../Common")

  target_compile_definitions(nModAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nModAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()

if(NMOD_ENABLE_TESTS)
  enable_testing()
endif()
