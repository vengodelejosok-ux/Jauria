cmake_minimum_required(VERSION 3.22)
project(Jauria VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.12
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Jauria
  PRODUCT_NAME "Jauria"
  COMPANY_NAME "Maxi Villarreal"
  PLUGIN_MANUFACTURER_CODE Mxvl
  PLUGIN_CODE Jaur
  FORMATS VST3)

target_sources(Jauria PRIVATE Jauria.cpp)
target_compile_definitions(Jauria PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Jauria
  PRIVATE juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags)
