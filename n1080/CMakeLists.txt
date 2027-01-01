cmake_minimum_required(VERSION 3.22)

project(n1080 VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(N1080_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(N1080_BUILD_ANALYSIS "Build offline DSP tests and 2x UI screenshot renderer" ON)
option(N1080_COPY_PLUGIN_AFTER_BUILD "Install plug-ins after building" OFF)

if(N1080_FETCH_JUCE)
  include(FetchContent)
  FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG master
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(juce)
else()
  find_package(JUCE 8 CONFIG REQUIRED)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions"
                   "${CMAKE_CURRENT_BINARY_DIR}/clap-juce-extensions" EXCLUDE_FROM_ALL)
endif()

set(N1080_FORMATS VST3)
if(APPLE)
  list(APPEND N1080_FORMATS AU)
endif()

juce_add_plugin(n1080
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.nbundleaudio.n1080
  PLUGIN_MANUFACTURER_CODE NBUD
  PLUGIN_CODE n108
  FORMATS ${N1080_FORMATS}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD ${N1080_COPY_PLUGIN_AFTER_BUILD}
  PRODUCT_NAME "n1080"
  VST3_CATEGORIES "Instrument" "Synth"
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
)

juce_generate_juce_header(n1080)

target_sources(n1080 PRIVATE
  Source/JV1080Model.h
  Source/XPChipDsp.h
  Source/WaveRom.h
  Source/SampleBankLoader.h
  Source/HardwareRomLoader.h
  Source/JV1080Sysex.h
  Source/FactoryPresets.h
  Source/JV1080Effects.h
  Source/JV1080Engine.h
  Source/PanelController.h
  Source/PluginProcessor.h
  Source/PluginProcessor.cpp
  Source/PluginEditor.h
  Source/PluginEditor.cpp
)

target_include_directories(n1080 PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/Source"
  "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
)

target_compile_definitions(n1080 PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(n1080 PRIVATE
  juce::juce_audio_processors
  juce::juce_audio_utils
  juce::juce_dsp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET n1080
    CLAP_ID "com.nbundleaudio.n1080"
    CLAP_FEATURES instrument synthesizer stereo
  )
endif()

if(N1080_BUILD_ANALYSIS)
  juce_add_console_app(n1080Analysis PRODUCT_NAME "n1080Analysis")
  target_sources(n1080Analysis PRIVATE
    Analysis/AnalysisMain.cpp
    Source/JV1080Model.h
    Source/XPChipDsp.h
    Source/WaveRom.h
    Source/SampleBankLoader.h
    Source/HardwareRomLoader.h
    Source/JV1080Sysex.h
    Source/FactoryPresets.h
    Source/JV1080Effects.h
    Source/JV1080Engine.h
    Source/PanelController.h
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
  )
  target_include_directories(n1080Analysis PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Common"
  )
  target_compile_definitions(n1080Analysis PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
  )
  target_link_libraries(n1080Analysis PRIVATE
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_dsp
  )
  enable_testing()
  add_test(NAME n1080Analysis COMMAND n1080Analysis)
endif()

if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
  foreach(wrapper n1080_AU n1080_CLAP)
    if(TARGET ${wrapper})
      add_custom_command(TARGET ${wrapper} POST_BUILD
        COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:${wrapper}>"
        VERBATIM)
    endif()
  endforeach()
endif()
