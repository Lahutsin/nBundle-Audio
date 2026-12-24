cmake_minimum_required(VERSION 3.22)

project(nDuck_JUCE VERSION 0.3.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NDUCK_FETCH_JUCE "Fetch JUCE via FetchContent" ON)
option(NDUCK_BUILD_TESTS "Build the nDuck console test runner" ON)

include(FetchContent)

set(NDUCK_PLUGIN_FORMATS VST3)

if(APPLE)
  list(APPEND NDUCK_PLUGIN_FORMATS AU)
endif()

if(NDUCK_FETCH_JUCE)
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

juce_add_plugin(nDuck
  VERSION ${PROJECT_VERSION}
  COMPANY_NAME "nBundle Audio"
  COMPANY_COPYRIGHT "nBundle Audio"
  BUNDLE_ID com.opensource.nduck
  PLUGIN_MANUFACTURER_CODE NDCK
  PLUGIN_CODE nDck
  FORMATS ${NDUCK_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE
  PRODUCT_NAME "nDuck"
  VST3_CATEGORIES "Fx" "Dynamics"
  # A plain audio effect (aufx), like nComp: Logic lists it under Audio FX.
  AU_MAIN_TYPE kAudioUnitType_Effect
)

juce_generate_juce_header(nDuck)

# Logic only sends MIDI to "MIDI-controlled effects" (aumf). The MIDI trigger therefore
# gets a second, AU-only build of the same code: "nDuck MIDI".
if(APPLE)
  juce_add_plugin(nDuckMIDI
    VERSION ${PROJECT_VERSION}
    COMPANY_NAME "nBundle Audio"
    COMPANY_COPYRIGHT "nBundle Audio"
    BUNDLE_ID com.opensource.nduck.midi
    PLUGIN_MANUFACTURER_CODE NDCK
    PLUGIN_CODE nDkM
    FORMATS AU
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PRODUCT_NAME "nDuck MIDI"
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
  )
endif()

set(NDUCK_CORE_SOURCES
  Source/Parameters.h
  Source/DuckCurve.cpp
  Source/DuckCurve.h
  Source/DuckEngine.cpp
  Source/DuckEngine.h
  Source/DuckAnalysis.cpp
  Source/DuckAnalysis.h
  Source/DspHelpers.h
  Source/FactoryPresets.h
)

set(NDUCK_UI_SOURCES
  Source/Theme.h
  Source/Widgets.cpp
  Source/Widgets.h
  Source/CurveEditor.cpp
  Source/CurveEditor.h
  Source/ScopeView.cpp
  Source/ScopeView.h
  Source/Panels.cpp
  Source/Panels.h
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
)

set(NDUCK_PLUGIN_TARGETS nDuck)
if(TARGET nDuckMIDI)
  list(APPEND NDUCK_PLUGIN_TARGETS nDuckMIDI)
endif()

foreach(plugin_target IN LISTS NDUCK_PLUGIN_TARGETS)
  target_sources(${plugin_target} PRIVATE
    ${NDUCK_CORE_SOURCES}
    ${NDUCK_UI_SOURCES}
  )

  target_include_directories(${plugin_target}
    PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/../../Common"
  )

  target_compile_definitions(${plugin_target}
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
      JUCE_VST3_CAN_REPLACE_VST2=0
  )

  target_link_libraries(${plugin_target}
    PRIVATE
      juce::juce_audio_utils
      juce::juce_dsp
    PUBLIC
      juce::juce_recommended_config_flags
      juce::juce_recommended_lto_flags
  )
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Common/clap-juce-extensions/CMakeLists.txt")
  clap_juce_extensions_plugin(TARGET nDuck
    CLAP_ID "com.opensource.nduck"
    CLAP_FEATURES audio-effect dynamics ducking
  )
  if(TARGET nDuckMIDI)
    clap_juce_extensions_plugin(TARGET nDuckMIDI
      CLAP_ID "com.opensource.nduck.midi"
      CLAP_FEATURES audio-effect dynamics ducking
    )
  endif()
endif()


if(NDUCK_BUILD_TESTS)
  juce_add_console_app(nDuckTests PRODUCT_NAME "nDuckTests")

  target_sources(nDuckTests PRIVATE
    Tests/TestsMain.cpp
    ${NDUCK_CORE_SOURCES}
  )

  target_include_directories(nDuckTests PRIVATE Source)

  target_compile_definitions(nDuckTests
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
  )

  target_link_libraries(nDuckTests
    PRIVATE
      juce::juce_audio_processors
    PUBLIC
      juce::juce_recommended_config_flags
    )
endif()

option(NDUCK_BUILD_SNAPSHOT "Build the UI snapshot tool used for docs/Plugin.png" ON)

if(NDUCK_BUILD_SNAPSHOT)
  juce_add_console_app(nDuckSnapshot PRODUCT_NAME "nDuckSnapshot")

  target_sources(nDuckSnapshot PRIVATE
    Tools/SnapshotMain.cpp
    ${NDUCK_CORE_SOURCES}
    ${NDUCK_UI_SOURCES}
  )

  target_include_directories(nDuckSnapshot PRIVATE Source "${CMAKE_CURRENT_SOURCE_DIR}/../../Common")

  target_compile_definitions(nDuckSnapshot
    PRIVATE
      JUCE_WEB_BROWSER=0
      JUCE_USE_CURL=0
      JucePlugin_Name="nDuck"
  )

  target_link_libraries(nDuckSnapshot
    PRIVATE
      juce::juce_audio_utils
      juce::juce_dsp
    PUBLIC
      juce::juce_recommended_config_flags
  )
endif()
