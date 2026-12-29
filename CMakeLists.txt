# SPDX-License-Identifier: AGPL-3.0-or-later
# openValkyrie: 3-Oscillator Stereo Trancegate Synthesizer (VST3 / AU / LV2 / CLAP / Standalone)
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment target")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS Universal architectures")
    endif()
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8)
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" OPENVANGUARD_VERSION LIMIT_COUNT 1)
string(STRIP "${OPENVANGUARD_VERSION}" OPENVANGUARD_VERSION)

project(openValkyrie VERSION ${OPENVANGUARD_VERSION} LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenAMSuite)
include(CTest)

option(OPENVANGUARD_BUILD_PLUGIN "Build JUCE 8 VST3 / AU / LV2 / CLAP / Standalone plugin" ON)
option(OPENVANGUARD_BUILD_TESTS "Build CTest unit and UI test suites" ON)
option(OPENVANGUARD_BUILD_SHOT "Build headless OpenVanguardShot screenshot & UI verifier" ON)
set(OPENVANGUARD_JUCE_DIR "" CACHE PATH "Optional local JUCE 8.0.9 source directory")

function(openvanguard_apply_flags TARGET_NAME)
    if(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE /O2 /W4 /Zc:lambda)
    else()
        # Use -iquote so root VERSION never shadows libc++ <version> on case-insensitive APFS.
        target_compile_options(${TARGET_NAME} PRIVATE
            -iquote "${CMAKE_CURRENT_SOURCE_DIR}"
            -O3 -Wall -Wextra -Wshadow)
    endif()
endfunction()

# 1. Pure C++17 DSP & 'VGRD' .fxb/.fxp core (zero JUCE dependency)
add_library(vanguard_core STATIC
    src/dsp/VanguardPatch.cpp
    src/dsp/VanguardOscillator.cpp
    src/dsp/VanguardFilter.cpp
    src/dsp/VanguardEffects.cpp
    src/dsp/VanguardEngine.cpp
    src/preset/VanguardFxb.cpp
)
set_target_properties(vanguard_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(vanguard_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
openvanguard_apply_flags(vanguard_core)

if(OPENVANGUARD_BUILD_TESTS)
    add_executable(test_vanguard_dsp tests/test_vanguard_dsp.cpp)
    target_link_libraries(test_vanguard_dsp PRIVATE vanguard_core)
    openvanguard_apply_flags(test_vanguard_dsp)
    add_test(NAME test_vanguard_dsp COMMAND test_vanguard_dsp)

    add_executable(test_vanguard_fxb tests/test_vanguard_fxb.cpp)
    target_link_libraries(test_vanguard_fxb PRIVATE vanguard_core)
    openvanguard_apply_flags(test_vanguard_fxb)
    add_test(NAME test_vanguard_fxb
             COMMAND test_vanguard_fxb "${CMAKE_CURRENT_SOURCE_DIR}/presets/Alan_M_Vanguard_Bank_A.fxb")
endif()

# 2. JUCE 8 Plugin, Headless Screenshot Verifier, and Processor/UI Test Suite
if(OPENVANGUARD_BUILD_PLUGIN OR OPENVANGUARD_BUILD_SHOT)
    if(OPENVANGUARD_JUCE_DIR AND EXISTS "${OPENVANGUARD_JUCE_DIR}/CMakeLists.txt")
        message(STATUS "[openVanguard] Using local JUCE at: ${OPENVANGUARD_JUCE_DIR}")
        add_subdirectory("${OPENVANGUARD_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(
            JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.9
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(JUCE)
    endif()

    juce_add_binary_data(OpenVanguardAssets
        HEADER_NAME "VanguardBinaryData.h"
        NAMESPACE VanguardBinaryData
        SOURCES
            fonts/Archivo-BoldItalic.ttf
            fonts/Archivo-SemiBoldItalic.ttf
            fonts/ArchivoCondensed-Bold.ttf
            fonts/ArchivoCondensed-BoldItalic.ttf
            fonts/ArchivoSemiCondensed-Bold.ttf
            fonts/JetBrainsMono-Medium.ttf
            fonts/Jost-Bold.ttf
            fonts/Jost-SemiBold.ttf
            fonts/Jost-Medium.ttf
            presets/Alan_M_Vanguard_Bank_A.fxb
    )
    set_target_properties(OpenVanguardAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(NOT MSVC)
        target_compile_options(OpenVanguardAssets PRIVATE -iquote "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    set(OPENVANGUARD_PLUGIN_SOURCES
        src/plugin/VanguardParams.h
        src/plugin/PluginProcessor.h
        src/plugin/PluginProcessor.cpp
        src/plugin/PluginEditor.h
        src/plugin/PluginEditor.cpp
        src/ui/VanguardFonts.h
        src/ui/VanguardWidgets.h
        src/ui/VanguardPanel.h
        src/ui/VanguardPanel.cpp
    )

    set(_formats VST3 Standalone)
    if(APPLE)
        list(APPEND _formats AU)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND _formats LV2)
    endif()

    if(OPENVANGUARD_BUILD_PLUGIN)
        juce_add_plugin(openValkyrie
            PRODUCT_NAME "openValkyrie"
            COMPANY_NAME "Alan Marcero"
            COMPANY_WEBSITE "https://github.com/alanmarcero/openValkyrie"
            BUNDLE_ID "com.alanmarcero.openvalkyrie"
            PLUGIN_MANUFACTURER_CODE Amrc
            PLUGIN_CODE Ovgd
            LV2URI "https://github.com/alanmarcero/openValkyrie"
            IS_SYNTH TRUE
            NEEDS_MIDI_INPUT TRUE
            NEEDS_MIDI_OUTPUT TRUE
            IS_MIDI_EFFECT FALSE
            EDITOR_WANTS_KEYBOARD_FOCUS TRUE
            COPY_PLUGIN_AFTER_BUILD FALSE
            MICROPHONE_PERMISSION_ENABLED FALSE
            AU_MAIN_TYPE kAudioUnitType_MusicDevice
            VST3_CATEGORIES Instrument Synth
            FORMATS ${_formats}
            ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
        )
        target_sources(openValkyrie PRIVATE ${OPENVANGUARD_PLUGIN_SOURCES})
        target_include_directories(openValkyrie PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(openValkyrie PUBLIC
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_VST3_CAN_REPLACE_VST2=0
            JUCE_REPORT_APP_USAGE=0
        )
        openvanguard_apply_flags(openValkyrie)
        target_link_libraries(openValkyrie
            PRIVATE
                vanguard_core
                OpenVanguardAssets
                juce::juce_audio_utils
                juce::juce_audio_processors
                juce::juce_gui_extra
                $<$<PLATFORM_ID:Linux>:atomic>
            PUBLIC
                juce::juce_recommended_config_flags
                juce::juce_recommended_lto_flags
        )
        openam_configure_audio_drivers(openValkyrie)
        openam_attach_low_latency_standalone(openValkyrie "${CMAKE_CURRENT_SOURCE_DIR}/src/suite/LowLatencyStandaloneApp.cpp")
        openam_add_clap_target(openValkyrie "com.alanmarcero.openvalkyrie" instrument synthesizer polyphonic stereo)
        openam_sign_macos_bundles(openValkyrie)
    endif()

    set(OPENVANGUARD_APP_DEFS
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_STANDALONE_APPLICATION=1
        JucePlugin_Build_Standalone=0
        JUCE_MODAL_LOOPS_PERMITTED=1
        JucePlugin_Name="openValkyrie"
        JucePlugin_VersionString="${OPENVANGUARD_VERSION}"
        JucePlugin_IsSynth=1
        JucePlugin_WantsMidiInput=1
        JucePlugin_ProducesMidiOutput=1
        JucePlugin_IsMidiEffect=0
        JucePlugin_EditorRequiresKeyboardFocus=1
    )

    if(OPENVANGUARD_BUILD_SHOT)
        juce_add_console_app(OpenVanguardShot PRODUCT_NAME "OpenVanguardShot")
        target_sources(OpenVanguardShot PRIVATE tools/render_screenshot.cpp ${OPENVANGUARD_PLUGIN_SOURCES})
        target_include_directories(OpenVanguardShot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(OpenVanguardShot PRIVATE ${OPENVANGUARD_APP_DEFS})
        openvanguard_apply_flags(OpenVanguardShot)
        target_link_libraries(OpenVanguardShot PRIVATE
            vanguard_core
            OpenVanguardAssets
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_gui_extra
            $<$<PLATFORM_ID:Linux>:atomic>
            juce::juce_recommended_config_flags
        )
    endif()

    if(OPENVANGUARD_BUILD_TESTS AND OPENVANGUARD_BUILD_PLUGIN)
        juce_add_console_app(test_vanguard_plugin PRODUCT_NAME "test_vanguard_plugin")
        target_sources(test_vanguard_plugin PRIVATE tests/test_vanguard_plugin.cpp ${OPENVANGUARD_PLUGIN_SOURCES})
        target_include_directories(test_vanguard_plugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(test_vanguard_plugin PRIVATE ${OPENVANGUARD_APP_DEFS})
        openvanguard_apply_flags(test_vanguard_plugin)
        target_link_libraries(test_vanguard_plugin PRIVATE
            vanguard_core
            OpenVanguardAssets
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_gui_extra
            $<$<PLATFORM_ID:Linux>:atomic>
            juce::juce_recommended_config_flags
        )
        add_test(NAME test_vanguard_plugin COMMAND test_vanguard_plugin)
    endif()
endif()
