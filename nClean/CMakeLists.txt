cmake_minimum_required(VERSION 3.22)

project(nClean_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NCLEAN_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NCLEAN_BUILD_ANALYSIS "Build the nClean offline DSP analysis harness" ON)
option(NCLEAN_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NCLEAN_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NCLEAN_PLUGIN_FORMATS AU)
endif()

if(NCLEAN_FETCH_JUCE)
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
  set(NCLEAN_HAS_CLAP ON)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions" "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
else()
  set(NCLEAN_HAS_CLAP OFF)
endif()

juce_add_plugin(nClean
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nclean
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nCln
  FORMATS ${NCLEAN_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD ${NCLEAN_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nClean"
  VST3_CATEGORIES "Fx" "Restoration"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nClean)

target_sources(nClean PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/PresetLibrary.h
  Source/NCleanProcessor.cpp
  Source/NCleanProcessor.h
)

target_compile_definitions(nClean
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nClean
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nClean
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(NCLEAN_HAS_CLAP)
  clap_juce_extensions_plugin(TARGET nClean
    CLAP_ID "com.nbundleaudio.nclean"
    CLAP_FEATURES audio-effect restoration utility
  )
endif()

if(NCLEAN_BUILD_ANALYSIS)
  juce_add_console_app(nCleanAnalysis
    PRODUCT_NAME "nCleanAnalysis"
  )

  target_sources(nCleanAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/PresetLibrary.h
    Source/NCleanProcessor.cpp
    Source/NCleanProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
  )

  target_include_directories(nCleanAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nCleanAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nCleanAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
