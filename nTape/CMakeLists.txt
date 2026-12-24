cmake_minimum_required(VERSION 3.22)

project(nTape_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NTAPE_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NTAPE_BUILD_ANALYSIS "Build the nTape offline DSP analysis harness" ON)
option(NTAPE_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NTAPE_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NTAPE_PLUGIN_FORMATS AU)
endif()

if(NTAPE_FETCH_JUCE)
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
  set(NTAPE_HAS_CLAP ON)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions" "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
else()
  set(NTAPE_HAS_CLAP OFF)
endif()

set(NTAPE_DEFS
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
)

juce_add_plugin(nTape
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.ntape
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nTp1
  FORMATS ${NTAPE_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD ${NTAPE_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nTape"
  VST3_CATEGORIES "Fx" "Distortion" "Modulation"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nTape)

target_sources(nTape PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/PresetLibrary.h
  Source/NTapeProcessor.cpp
  Source/NTapeProcessor.h
)

target_compile_definitions(nTape
  PRIVATE
    ${NTAPE_DEFS}
)

target_include_directories(nTape
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nTape
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(NTAPE_HAS_CLAP)
  clap_juce_extensions_plugin(TARGET nTape
    CLAP_ID "com.nbundleaudio.ntape"
    CLAP_FEATURES audio-effect distortion modulation vintage tape
  )
endif()

if(NTAPE_BUILD_ANALYSIS)
  juce_add_console_app(nTapeAnalysis
    PRODUCT_NAME "nTapeAnalysis"
  )

  target_sources(nTapeAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/PresetLibrary.h
    Source/NTapeProcessor.cpp
    Source/NTapeProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
  )

  target_include_directories(nTapeAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nTapeAnalysis
    PRIVATE
      ${NTAPE_DEFS}
  )

  target_link_libraries(nTapeAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
