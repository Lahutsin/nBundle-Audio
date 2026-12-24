cmake_minimum_required(VERSION 3.22)

project(nMix_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NMIX_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NMIX_BUILD_ANALYSIS "Build the nMix multi-instance DSP analysis harness" ON)
option(NMIX_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NMIX_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NMIX_PLUGIN_FORMATS AU)
endif()

if(NMIX_FETCH_JUCE)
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

set(NMIX_HAS_CLAP OFF)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions" "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
  set(NMIX_HAS_CLAP ON)
endif()

juce_add_plugin(nMix
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nmix
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nMx1
  FORMATS ${NMIX_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NMIX_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nMix"
  VST3_CATEGORIES "Fx" "Tools" "Mastering"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nMix)

target_sources(nMix PRIVATE
  Source/Parameters.h
  Source/GenreTargets.h
  Source/MixBusHub.h
  Source/MixBusHub.cpp
  Source/SongAnalysis.h
  Source/AutoMix.cpp
  Source/AnalyticalPhaseEngine.h
  Source/AnalyticalPhaseEngine.cpp
  Source/NMixProcessor.h
  Source/NMixProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginProcessor.cpp
  Source/PluginEditor.h
  Source/PluginEditor.cpp
)

target_compile_definitions(nMix
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nMix
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nMix
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
)

if(NMIX_HAS_CLAP)
  clap_juce_extensions_plugin(TARGET nMix
    CLAP_ID "com.nbundleaudio.nmix"
    CLAP_FEATURES audio-effect mixing mastering equalizer compressor phase
  )
endif()

if(NMIX_BUILD_ANALYSIS)
  juce_add_console_app(nMixAnalysis
    PRODUCT_NAME "nMixAnalysis"
  )

  target_sources(nMixAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/GenreTargets.h
    Source/MixBusHub.h
    Source/MixBusHub.cpp
    Source/SongAnalysis.h
    Source/AutoMix.cpp
    Source/AnalyticalPhaseEngine.h
    Source/AnalyticalPhaseEngine.cpp
    Source/NMixProcessor.h
    Source/NMixProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
  )

  target_include_directories(nMixAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nMixAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nMixAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_audio_formats
      juce::juce_dsp
  )
endif()
