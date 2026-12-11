cmake_minimum_required(VERSION 3.24)

# Must be set before the first project() call to take effect. Only applied when
# this repo is the top-level project; a consumer keeps its own deployment target.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment target" FORCE)
endif()

# C is enabled for the same reason the plugin repos do it: JUCE's juceaide and
# some find-modules expect the C toolchain to exist.
project(basilica_common VERSION 0.1.0 LANGUAGES C CXX)

# ==============================================================================
# Library targets (always defined, also when consumed via CPM)
#
# Both targets are INTERFACE targets that hand the consumer source files and an
# include directory. The sources are compiled inside the consumer's own targets,
# with the consumer's JUCE module configuration and compile definitions. There
# is deliberately no STATIC/OBJECT library here: it would bake one JUCE module
# configuration into a binary that every plugin has to link.
#
# The consumer must link the JUCE modules itself:
#   basilica::presets    juce_audio_processors, juce_gui_basics
#   basilica::gui_common juce_gui_basics (juce_core for Flicker.h)
# This repo never calls CPMAddPackage(JUCE) when it is not the top-level project.
# ==============================================================================

set(BASILICA_COMMON_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/src")

add_library(basilica_presets INTERFACE)
add_library(basilica::presets ALIAS basilica_presets)

target_compile_features(basilica_presets INTERFACE cxx_std_20)
target_include_directories(basilica_presets INTERFACE "${BASILICA_COMMON_SRC_DIR}")
target_sources(basilica_presets INTERFACE
    "${BASILICA_COMMON_SRC_DIR}/presets/Localisation.cpp"
    "${BASILICA_COMMON_SRC_DIR}/presets/PresetBar.cpp"
    "${BASILICA_COMMON_SRC_DIR}/presets/PresetManager.cpp")

add_library(basilica_gui_common INTERFACE)
add_library(basilica::gui_common ALIAS basilica_gui_common)

target_compile_features(basilica_gui_common INTERFACE cxx_std_20)
target_include_directories(basilica_gui_common INTERFACE "${BASILICA_COMMON_SRC_DIR}")
# Header-only today; the headers are listed so IDE generators show them.
target_sources(basilica_gui_common INTERFACE
    "${BASILICA_COMMON_SRC_DIR}/gui/Flicker.h"
    "${BASILICA_COMMON_SRC_DIR}/gui/KeyboardSteps.h"
    "${BASILICA_COMMON_SRC_DIR}/gui/PlateTypography.h")

# ==============================================================================
# Top-level build only: JUCE, Catch2, and the Tests target
# ==============================================================================

if(NOT PROJECT_IS_TOP_LEVEL)
    return()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

include(cmake/CPM.cmake)

# CPMAddPackage respects the CPM_SOURCE_CACHE environment variable, reusing a
# shared package cache across builds and checkouts.
if(DEFINED ENV{CPM_SOURCE_CACHE})
    message(STATUS "basilica_common: using CPM_SOURCE_CACHE at $ENV{CPM_SOURCE_CACHE}")
endif()

CPMAddPackage(
    NAME JUCE
    GITHUB_REPOSITORY juce-framework/JUCE
    GIT_TAG 8.0.18-security
    GIT_SHALLOW TRUE
)

CPMAddPackage(
    NAME Catch2
    GITHUB_REPOSITORY catchorg/Catch2
    GIT_TAG v3.16.1
    GIT_SHALLOW TRUE
)

enable_testing()
set(CTEST_OUTPUT_ON_FAILURE ON)

# The sources under test are compiled straight into the Tests executable, the
# same way a plugin target compiles them.
file(GLOB_RECURSE BasilicaCommonTestSources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h")

add_executable(Tests ${BasilicaCommonTestSources})

target_compile_features(Tests PRIVATE cxx_std_20)

target_include_directories(Tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")

target_compile_definitions(Tests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    # Absolute path to tests/, so the binary finds tests/data regardless of the
    # working directory ctest happens to use.
    BASILICA_COMMON_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests"
)

# juce_cryptography: juce::SHA256, used to verify the corpus manifest hashes.
target_link_libraries(Tests PRIVATE
    basilica::presets
    basilica::gui_common
    juce::juce_audio_utils
    juce::juce_cryptography
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
    Catch2::Catch2
)

set_target_properties(Tests PROPERTIES XCODE_GENERATE_SCHEME ON)

include(${Catch2_SOURCE_DIR}/extras/Catch.cmake)

if(CMAKE_GENERATOR STREQUAL "Xcode")
    set(BasilicaCommonDiscoveryMode PRE_TEST)
else()
    set(BasilicaCommonDiscoveryMode POST_BUILD)
endif()

catch_discover_tests(Tests DISCOVERY_MODE ${BasilicaCommonDiscoveryMode})
