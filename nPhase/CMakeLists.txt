cmake_minimum_required(VERSION 3.22)

project(nPhase_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NPHASE_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NPHASE_BUILD_ANALYSIS "Build the nPhase offline DSP analysis harness" ON)
option(NPHASE_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NPHASE_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NPHASE_PLUGIN_FORMATS AU)
endif()

if(NPHASE_FETCH_JUCE)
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
  set(NPHASE_HAS_CLAP ON)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions" "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
else()
  set(NPHASE_HAS_CLAP OFF)
endif()

set(NPHASE_HOST_DEFS
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_PLUGINHOST_VST3=1
)
if(APPLE)
  list(APPEND NPHASE_HOST_DEFS JUCE_PLUGINHOST_AU=1)
endif()

juce_add_plugin(nPhase
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nphase
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nPh1
  FORMATS ${NPHASE_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD ${NPHASE_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nPhase"
  VST3_CATEGORIES "Fx" "Tools"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nPhase)

target_sources(nPhase PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/PresetLibrary.h
  Source/PluginHostChain.cpp
  Source/PluginHostChain.h
  Source/PhaseEngine.cpp
  Source/PhaseEngine.h
)

target_compile_definitions(nPhase
  PRIVATE
    ${NPHASE_HOST_DEFS}
)

target_include_directories(nPhase
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nPhase
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(NPHASE_HAS_CLAP)
  clap_juce_extensions_plugin(TARGET nPhase
    CLAP_ID "com.nbundleaudio.nphase"
    CLAP_FEATURES audio-effect utility phase stereo
  )
endif()

if(NPHASE_BUILD_ANALYSIS)
  juce_add_console_app(nPhaseAnalysis
    PRODUCT_NAME "nPhaseAnalysis"
  )

  target_sources(nPhaseAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/PresetLibrary.h
    Source/PluginHostChain.cpp
    Source/PluginHostChain.h
    Source/PhaseEngine.cpp
    Source/PhaseEngine.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
  )

  target_include_directories(nPhaseAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nPhaseAnalysis
    PRIVATE
      ${NPHASE_HOST_DEFS}
  )

  target_link_libraries(nPhaseAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
