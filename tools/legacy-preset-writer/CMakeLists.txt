cmake_minimum_required(VERSION 3.27)

# Standalone project: it is NOT part of the basilica-common build and is never
# added by add_subdirectory(). generate_corpus.py configures it once, for all
# groups of (plugin, release tag) at the same time.
#
#   LEGACY_GROUPS_FILE  CMake script written by generate_corpus.py. It sets
#                         LEGACY_GROUP_NAMES            list of group names
#                         LEGACY_GROUP_<name>_SRC       the group's extracted src/ directory
#                         LEGACY_GROUP_<name>_NAMESPACE namespace of its createParameterLayout()
#   LEGACY_CPM_FILE     path of cmake/CPM.cmake
#   LEGACY_JUCE_TAG     JUCE tag to build against (default: the 8.0.14 pin the
#                       plugin releases were built with)
#
# JUCE's module sources are compiled once, into the static library juce_host.
# Every group's executable gets only the compile-side usage requirements of the
# modules, so adding a group costs three translation units, not a JUCE build.
project(legacy_preset_writer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

foreach(required LEGACY_GROUPS_FILE LEGACY_CPM_FILE)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "${required} must be set")
    endif()
endforeach()

if(NOT DEFINED LEGACY_JUCE_TAG)
    set(LEGACY_JUCE_TAG 8.0.14)
endif()

include("${LEGACY_CPM_FILE}")
include("${LEGACY_GROUPS_FILE}")

CPMAddPackage(
    NAME JUCE
    GITHUB_REPOSITORY juce-framework/JUCE
    GIT_TAG ${LEGACY_JUCE_TAG}
    GIT_SHALLOW TRUE
)

set(juceDefinitions
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

# The JUCE modules, compiled once.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/juce_host.cpp"
    "// Intentionally empty: the JUCE module sources are added by the linked modules.\n")
add_library(juce_host STATIC "${CMAKE_CURRENT_BINARY_DIR}/juce_host.cpp")
target_compile_definitions(juce_host PRIVATE ${juceDefinitions})
target_link_libraries(juce_host PRIVATE
    juce::juce_audio_processors
    juce::juce_gui_basics
    juce::juce_cryptography
    juce::juce_recommended_config_flags)

foreach(group IN LISTS LEGACY_GROUP_NAMES)
    set(srcDir "${LEGACY_GROUP_${group}_SRC}")

    # Optional features of the historical PresetManager, detected from the
    # extracted sources so the harness compiles against every writer variant.
    file(READ "${srcDir}/presets/PresetManager.h" legacyHeader)

    set(legacyDefinitions "")
    set(legacySources
        "${CMAKE_CURRENT_LIST_DIR}/main.cpp"
        "${srcDir}/presets/PresetManager.cpp"
        "${srcDir}/params/ParameterLayout.cpp")

    string(FIND "${legacyHeader}" "legacyParameterDefaults" hasLegacyDefaults)
    if(NOT hasLegacyDefaults EQUAL -1)
        list(APPEND legacyDefinitions LEGACY_HAS_LEGACY_PARAMETER_DEFAULTS)
    endif()

    string(FIND "${legacyHeader}" "migrateFromSchemaVersion" hasSchemaMigration)
    if(NOT hasSchemaMigration EQUAL -1)
        list(APPEND legacyDefinitions LEGACY_HAS_SCHEMA_MIGRATION)
    endif()

    string(FIND "${legacyHeader}" "setExtraFieldCallbacks" hasExtraFieldHooks)
    if(NOT hasExtraFieldHooks EQUAL -1)
        list(APPEND legacyDefinitions LEGACY_HAS_EXTRA_FIELD_HOOKS)
    endif()

    if(EXISTS "${srcDir}/presets/IrReference.cpp")
        list(APPEND legacyDefinitions LEGACY_HAS_IR_REFERENCE)
        list(APPEND legacySources "${srcDir}/presets/IrReference.cpp")
    endif()

    set(target "writer_${group}")
    add_executable(${target} ${legacySources})

    target_include_directories(${target} PRIVATE "${srcDir}")

    target_compile_definitions(${target} PRIVATE
        ${legacyDefinitions}
        ${juceDefinitions}
        LEGACY_LAYOUT_NAMESPACE=${LEGACY_GROUP_${group}_NAMESPACE})

    target_link_libraries(${target} PRIVATE
        juce_host
        $<COMPILE_ONLY:juce::juce_audio_processors>
        $<COMPILE_ONLY:juce::juce_gui_basics>
        $<COMPILE_ONLY:juce::juce_cryptography>
        $<COMPILE_ONLY:juce::juce_recommended_config_flags>)
endforeach()
