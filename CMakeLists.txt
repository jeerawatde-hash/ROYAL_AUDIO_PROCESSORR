cmake_minimum_required(VERSION 3.22)
project(ROYAL_AUDIO_PROCESSOR VERSION 1.3.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.6
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(ROYAL_AUDIO_PROCESSOR
  VERSION "${PROJECT_VERSION}"
  PRODUCT_NAME "ROYAL AUDIO PROCESSOR"
  COMPANY_NAME "ROYAL AUDIO")

juce_generate_juce_header(ROYAL_AUDIO_PROCESSOR)

target_sources(ROYAL_AUDIO_PROCESSOR PRIVATE
  Source/Main.cpp
  Source/AudioEngine.h
  Source/AudioEngine.cpp
  Source/MainComponent.h
  Source/MainComponent.cpp)

target_compile_definitions(ROYAL_AUDIO_PROCESSOR PRIVATE
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:ROYAL_AUDIO_PROCESSOR,JUCE_PRODUCT_NAME>"
  JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")

target_link_libraries(ROYAL_AUDIO_PROCESSOR PRIVATE
  juce::juce_audio_utils
  juce::juce_dsp
  juce::juce_gui_extra
  juce::juce_recommended_config_flags
  juce::juce_recommended_lto_flags
  juce::juce_recommended_warning_flags)
