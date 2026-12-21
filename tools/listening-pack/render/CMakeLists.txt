cmake_minimum_required(VERSION 3.24)
project(BasilicaRender VERSION 0.1.0 LANGUAGES C CXX OBJC OBJCXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
# JUCE_DIR: the checkout already in the CPM cache (same tag as the plug-ins).
add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)

juce_add_console_app(render PRODUCT_NAME "render")
target_sources(render PRIVATE main.cpp)
target_compile_definitions(render PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(render PRIVATE
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_recommended_config_flags)
