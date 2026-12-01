cmake_minimum_required (VERSION 3.22)

# RT Studio - a personal audio + MIDI workstation for Rufus Troutman.
# Built on JUCE and Tracktion Engine (GPLv3; personal use).

if (APPLE)
    set (CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
    if (NOT CMAKE_OSX_ARCHITECTURES)
        set (CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
    endif()
endif()

project (RTStudio VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)

set (TE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/tracktion_engine")

# Small engine patches RT Studio relies on (applied once to the submodule checkout).
foreach (patch tracktion-per-track-monitor.patch tracktion-render-bus-tracks.patch)
    set (patchFile "${CMAKE_CURRENT_SOURCE_DIR}/patches/${patch}")
    execute_process (COMMAND git apply --check "${patchFile}" WORKING_DIRECTORY "${TE_DIR}"
                     RESULT_VARIABLE canApply OUTPUT_QUIET ERROR_QUIET)
    if (canApply EQUAL 0)
        execute_process (COMMAND git apply "${patchFile}" WORKING_DIRECTORY "${TE_DIR}" RESULT_VARIABLE applyResult)
        if (NOT applyResult EQUAL 0)
            message (FATAL_ERROR "Couldn't apply ${patch}")
        endif()
        message (STATUS "Applied engine patch ${patch}")
    else()
        execute_process (COMMAND git apply --reverse --check "${patchFile}" WORKING_DIRECTORY "${TE_DIR}"
                         RESULT_VARIABLE alreadyApplied OUTPUT_QUIET ERROR_QUIET)
        if (NOT alreadyApplied EQUAL 0)
            message (FATAL_ERROR "Engine patch ${patch} doesn't fit this Tracktion Engine version")
        endif()
    endif()
endforeach()

add_subdirectory ("${TE_DIR}/modules/juce" juce_build)
add_subdirectory ("${TE_DIR}/modules" tracktion_build)

juce_add_gui_app (RTStudio
    PRODUCT_NAME "RT Studio"
    COMPANY_NAME "R. Troutman"
    BUNDLE_ID "com.rtroutman.rtstudio"
    VERSION ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "RT Studio records audio from your interface."
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    PLUGINHOST_AU TRUE)

juce_generate_juce_header (RTStudio)

target_sources (RTStudio PRIVATE
    src/Main.cpp
    src/Session.cpp
    src/MidiTools.cpp
    src/TransportBar.cpp
    src/ArrangeView.cpp
    src/MixerView.cpp
    src/PianoRoll.cpp
    src/AudioClipEditor.cpp
    src/MainComponent.cpp)

target_include_directories (RTStudio PRIVATE src)

target_compile_definitions (RTStudio PRIVATE
    JUCE_PLUGINHOST_AU=1
    JUCE_PLUGINHOST_VST3=1
    $<$<PLATFORM_ID:Linux>:JUCE_PLUGINHOST_LADSPA=1>
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)

target_link_libraries (RTStudio PRIVATE
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)

if (CMAKE_CXX_COMPILER_ID MATCHES "GNU")
    target_compile_options (RTStudio PRIVATE -Wno-unknown-pragmas)
endif()

if (APPLE)
    target_compile_options (RTStudio PRIVATE "-fno-aligned-allocation")
endif()

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries (RTStudio PRIVATE "-latomic")
endif()

# Headless self-test (used on the build server to check the engine wiring).
option (RT_BUILD_SELFTEST "Build the headless self-test" ON)
