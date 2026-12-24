cmake_minimum_required(VERSION 3.22)
project(AetherisHost VERSION 0.1.0)

# Test host: runs the real AetherisAudioProcessor and editor inside a console
# app, so the plugin can be checked without a DAW. Expected layout:
#   AUDIOPLUGINS/JUCE
#   AUDIOPLUGINS/Aetheris/Tests/host   (this folder)
set(AETHERIS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

add_subdirectory("${AETHERIS_ROOT}/../JUCE" JUCE)

juce_add_binary_data(AetherisFonts SOURCES
    "${AETHERIS_ROOT}/Resources/Montserrat-Regular.ttf"
    "${AETHERIS_ROOT}/Resources/Montserrat-Bold.ttf")
set_target_properties(AetherisFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

juce_add_console_app(AetherisHost PRODUCT_NAME "AetherisHost")
juce_generate_juce_header(AetherisHost)

target_sources(AetherisHost PRIVATE
    main.cpp
    "${AETHERIS_ROOT}/Source/PluginProcessor.cpp"
    "${AETHERIS_ROOT}/Source/PluginEditor.cpp")

target_include_directories(AetherisHost PRIVATE "${AETHERIS_ROOT}/Source")

target_compile_definitions(AetherisHost PRIVATE
    JucePlugin_Name="Aetheris"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(AetherisHost PRIVATE
    AetherisFonts
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
