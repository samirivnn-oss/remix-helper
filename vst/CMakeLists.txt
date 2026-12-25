cmake_minimum_required(VERSION 3.22)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(RemixHelperVST VERSION 0.4.0)
set(CMAKE_CXX_STANDARD 17)
if(DEFINED JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} juce)
else()
  include(FetchContent)
  FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.9 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(RemixHelper
  PRODUCT_NAME "Remix Helper"
  COMPANY_NAME "Remix Helper"
  PLUGIN_MANUFACTURER_CODE Rmxh
  PLUGIN_CODE Rhlp
  FORMATS VST3
  VST3_CATEGORIES Fx Tools
  COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(RemixHelper PRIVATE src/Plugin.cpp)
target_compile_definitions(RemixHelper PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(RemixHelper PRIVATE juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
