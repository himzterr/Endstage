cmake_minimum_required(VERSION 3.25)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(Endstage VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ENDSTAGE_INSTALL_AFTER_BUILD "Copy the plugins to the user's plug-in folders" ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a # 9.0.7
    SYSTEM)
FetchContent_MakeAvailable(JUCE)

# The sound engine. It must never depend on JUCE.
add_library(endstage_dsp INTERFACE)
target_include_directories(endstage_dsp INTERFACE dsp/include)

# Changing COMPANY_NAME or either code makes DAWs treat this as a different plugin,
# which breaks saved projects.
juce_add_plugin(Endstage
    PRODUCT_NAME "Endstage"
    COMPANY_NAME "Himzter"
    BUNDLE_ID com.himzter.endstage
    PLUGIN_MANUFACTURER_CODE Hmzt
    PLUGIN_CODE Ends
    FORMATS VST3 AU
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Mastering
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD ${ENDSTAGE_INSTALL_AFTER_BUILD})

target_sources(Endstage PRIVATE
    plugin/Assistant.cpp
    plugin/PluginProcessor.cpp
    plugin/PluginEditor.cpp)

juce_add_binary_data(endstage_fonts SOURCES
    plugin/fonts/InstrumentSans-Regular.ttf
    plugin/fonts/InstrumentSans-Medium.ttf
    plugin/fonts/InstrumentSans-SemiBold.ttf)
set_target_properties(endstage_fonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_compile_definitions(Endstage PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Endstage
    PRIVATE
        endstage_dsp
        endstage_fonts
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

enable_testing()
add_executable(endstage_dsp_tests tests/DspTests.cpp)
target_link_libraries(endstage_dsp_tests PRIVATE endstage_dsp)
target_compile_options(endstage_dsp_tests PRIVATE -Wall -Wextra -Wconversion -Werror)
foreach(group gain meter loudness clipper eq glue warmth width chain analysis match)
    add_test(NAME dsp_${group} COMMAND endstage_dsp_tests ${group})
endforeach()

foreach(tool Benchmark Render)
    string(TOLOWER endstage_${tool} name)
    add_executable(${name} tools/${tool}.cpp)
    target_link_libraries(${name} PRIVATE endstage_dsp)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wconversion -Werror)
endforeach()

add_executable(endstage_plugin_tests tests/PluginTests.cpp)
target_link_libraries(endstage_plugin_tests PRIVATE Endstage endstage_dsp endstage_fonts juce::juce_audio_utils)
foreach(group assistant basics)
    add_test(NAME plugin_${group} COMMAND endstage_plugin_tests ${group})
endforeach()
