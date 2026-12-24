cmake_minimum_required(VERSION 3.22)

project(nDelay_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NDELAY_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NDELAY_ENABLE_TESTS "Build nDelay JUCE tests" OFF)
option(NDELAY_BUILD_ANALYSIS "Build the nDelay offline DSP analysis harness" ON)
option(NDELAY_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NDELAY_PLUGIN_FORMATS VST3)

if(APPLE)
  list(APPEND NDELAY_PLUGIN_FORMATS AU)
endif()

if(NDELAY_FETCH_JUCE)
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

juce_add_plugin(nDelay
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.ndelay
  PLUGIN_MANUFACTURER_CODE NDLY
  PLUGIN_CODE nDl1
  FORMATS ${NDELAY_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NDELAY_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nDelay"
  VST3_CATEGORIES "Fx" "Delay"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nDelay)

set(NDELAY_PRIVATE_LIBS
  juce::juce_audio_utils
  juce::juce_dsp
)

target_sources(nDelay PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NDelayProcessor.cpp
  Source/NDelayProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nDelay
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nDelay
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nDelay
  PRIVATE
    ${NDELAY_PRIVATE_LIBS}
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nDelay
    CLAP_ID "com.nbundleaudio.ndelay"
    CLAP_FEATURES audio-effect delay stereo
  )
endif()

if(NDELAY_BUILD_ANALYSIS)
  juce_add_console_app(nDelayAnalysis
    PRODUCT_NAME "nDelayAnalysis"
  )

  target_sources(nDelayAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NDelayProcessor.cpp
    Source/NDelayProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nDelayAnalysis PRIVATE Source "${CMAKE_CURRENT_SOURCE_DIR}/../../Common")

  target_compile_definitions(nDelayAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nDelayAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()

if(NDELAY_ENABLE_TESTS)
  enable_testing()
endif()
