cmake_minimum_required(VERSION 3.22)
project(Carnifice VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(Carnifice
    PRODUCT_NAME "Carnifice" COMPANY_NAME "MeuEstudio"
    PLUGIN_MANUFACTURER_CODE Meus PLUGIN_CODE Carn
    FORMATS VST3 Standalone
    MICROPHONE_PERMISSION_ENABLED TRUE)
target_sources(Carnifice PRIVATE Source/Plugin.cpp)
target_compile_definitions(Carnifice PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Carnifice PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
