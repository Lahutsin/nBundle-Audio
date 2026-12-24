cmake_minimum_required(VERSION 3.22)

project(nImage_JUCE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NIMAGE_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NIMAGE_BUILD_ANALYSIS "Build the nImage offline DSP analysis harness" ON)
option(NIMAGE_COPY_PLUGIN_AFTER_BUILD "Copy built plug-ins to standard system folders" OFF)

include(FetchContent)

set(NIMAGE_PLUGIN_FORMATS VST3)
if(APPLE)
  list(APPEND NIMAGE_PLUGIN_FORMATS AU)
endif()

if(NIMAGE_FETCH_JUCE)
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

juce_add_plugin(nImage
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.nimage
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE nIm1
  FORMATS ${NIMAGE_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD ${NIMAGE_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "nImage"
  VST3_CATEGORIES "Fx" "Spatial"
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nImage)

target_sources(nImage PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/Parameters.h
  Source/NImageProcessor.cpp
  Source/NImageProcessor.h
  Source/PresetLibrary.h
)

target_compile_definitions(nImage
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(nImage
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_link_libraries(nImage
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nImage
    CLAP_ID "com.nbundleaudio.nimage"
    CLAP_FEATURES audio-effect stereo-widener utility
  )
endif()

if(NIMAGE_BUILD_ANALYSIS)
  juce_add_console_app(nImageAnalysis
    PRODUCT_NAME "nImageAnalysis"
  )

  target_sources(nImageAnalysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/Parameters.h
    Source/NImageProcessor.cpp
    Source/NImageProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/PresetLibrary.h
  )

  target_include_directories(nImageAnalysis PRIVATE
    Source
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )

  target_compile_definitions(nImageAnalysis
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nImageAnalysis
    PRIVATE
      juce::juce_audio_processors
      juce::juce_audio_utils
      juce::juce_dsp
  )
endif()
