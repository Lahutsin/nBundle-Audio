cmake_minimum_required(VERSION 3.22)
project(nDrumix_JUCE VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
option(NDRUMIX_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NDRUMIX_BUILD_ANALYSIS "Build offline tests and screenshot renderer" ON)
option(NDRUMIX_COPY_PLUGIN_AFTER_BUILD "Install plug-ins after building" OFF)
if(NDRUMIX_FETCH_JUCE)
  include(FetchContent)
  FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG master GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(juce)
else()
  find_package(JUCE 8 CONFIG REQUIRED)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  add_subdirectory(../Common/clap-juce-extensions clap EXCLUDE_FROM_ALL)
endif()
set(formats VST3)
if(APPLE)
  list(APPEND formats AU)
endif()
juce_add_plugin(nDrumix
  COMPANY_NAME "nBundle Audio" BUNDLE_ID com.nbundleaudio.ndrumix
  PLUGIN_MANUFACTURER_CODE NBUD PLUGIN_CODE nDr1
  FORMATS ${formats} PRODUCT_NAME "nDrumix"
  IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
  COPY_PLUGIN_AFTER_BUILD ${NDRUMIX_COPY_PLUGIN_AFTER_BUILD}
  VST3_CATEGORIES Instrument Drum Sampler
  AU_MAIN_TYPE kAudioUnitType_MusicDevice)
target_sources(nDrumix PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(nDrumix PUBLIC Source ../Common)
target_compile_definitions(nDrumix PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(nDrumix PRIVATE juce::juce_audio_processors juce::juce_audio_formats)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nDrumix CLAP_ID "com.nbundleaudio.ndrumix"
    CLAP_FEATURES instrument sampler drum stereo)
endif()
if(NDRUMIX_BUILD_ANALYSIS)
  add_executable(nDrumixAnalysis)
  set_target_properties(nDrumixAnalysis PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/nDrumixAnalysis_artefacts/$<CONFIG>")
  target_sources(nDrumixAnalysis PRIVATE Analysis/AnalysisMain.cpp)
  target_include_directories(nDrumixAnalysis PRIVATE "$<TARGET_PROPERTY:nDrumix,INCLUDE_DIRECTORIES>")
  target_link_libraries(nDrumixAnalysis PRIVATE nDrumix)
  enable_testing()
  add_test(NAME nDrumixAnalysis COMMAND nDrumixAnalysis)
endif()

# Ad-hoc signatures for local macOS builds, after the wrappers finish packaging.
if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
  foreach(wrapper nDrumix_AU nDrumix_CLAP)
    if(TARGET ${wrapper})
      add_custom_command(TARGET ${wrapper} POST_BUILD
        COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:${wrapper}>"
        VERBATIM)
    endif()
  endforeach()
endif()
