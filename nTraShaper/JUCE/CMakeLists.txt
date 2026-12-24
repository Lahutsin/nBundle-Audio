cmake_minimum_required(VERSION 3.22)

project(nTraShaper_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NTRASHAPER_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NTRASHAPER_BUILD_ANALYSIS "Build the nTraShaper offline DSP analysis harness" ON)
option(NTRASHAPER_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NTRASHAPER_PLUGIN_FORMATS VST3)

if(APPLE)
  list(APPEND NTRASHAPER_PLUGIN_FORMATS AU)
endif()

if(NTRASHAPER_FETCH_JUCE)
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

juce_add_plugin(nTraShaper
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.ntrashaper
  PLUGIN_MANUFACTURER_CODE NTRS
  PLUGIN_CODE nTs1
  FORMATS ${NTRASHAPER_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NTRASHAPER_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nTraShaper"
  VST3_CATEGORIES "Fx" "Dynamics"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nTraShaper)

target_sources(nTraShaper PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NTraShaperProcessor.cpp
  Source/NTraShaperProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nTraShaper
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nTraShaper
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nTraShaper
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nTraShaper
    CLAP_ID "com.nbundleaudio.ntrashaper"
    CLAP_FEATURES audio-effect transient-shaper dynamics
  )
endif()

if(NTRASHAPER_BUILD_ANALYSIS)
  juce_add_console_app(nTraShaperAnalysis
    PRODUCT_NAME "nTraShaperAnalysis"
  )

  target_sources(nTraShaperAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NTraShaperProcessor.cpp
    Source/NTraShaperProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nTraShaperAnalysis PRIVATE Source "${CMAKE_CURRENT_SOURCE_DIR}/../../Common")

  target_compile_definitions(nTraShaperAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nTraShaperAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
