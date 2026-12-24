cmake_minimum_required(VERSION 3.22)

project(nVerDel_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NVERDEL_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NVERDEL_BUILD_ANALYSIS "Build the nVerDel offline DSP analysis harness" ON)
option(NVERDEL_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NVERDEL_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NVERDEL_PLUGIN_FORMATS AU)
endif()

if(NVERDEL_FETCH_JUCE)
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

juce_add_plugin(nVerDel
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nverdel
  PLUGIN_MANUFACTURER_CODE NVRD
  PLUGIN_CODE nVd1
  FORMATS ${NVERDEL_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NVERDEL_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nVerDel"
  VST3_CATEGORIES "Fx" "Reverb" "Delay"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nVerDel)

target_sources(nVerDel PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NVerDelProcessor.cpp
  Source/NVerDelProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nVerDel
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nVerDel
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
)

target_link_libraries(nVerDel
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nVerDel
    CLAP_ID "com.nbundleaudio.nverdel"
    CLAP_FEATURES audio-effect reverb delay stereo
  )
endif()

if(NVERDEL_BUILD_ANALYSIS)
  juce_add_console_app(nVerDelAnalysis
    PRODUCT_NAME "nVerDelAnalysis"
  )

  target_sources(nVerDelAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NVerDelProcessor.cpp
    Source/NVerDelProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nVerDelAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
  )

  target_compile_definitions(nVerDelAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nVerDelAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
