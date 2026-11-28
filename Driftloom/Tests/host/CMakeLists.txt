cmake_minimum_required(VERSION 3.22)
project(DriftloomHost VERSION 0.1.0)

# Test host: runs the real DriftloomAudioProcessor and editor inside a console
# app, so the plugin can be checked without a DAW. Expected layout:
#   AUDIOPLUGINS/JUCE
#   AUDIOPLUGINS/Driftloom/Tests/host   (this folder)
set(DRIFTLOOM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

add_subdirectory("${DRIFTLOOM_ROOT}/../JUCE" JUCE)

juce_add_binary_data(DriftloomFonts SOURCES
    "${DRIFTLOOM_ROOT}/Resources/Montserrat-Regular.ttf"
    "${DRIFTLOOM_ROOT}/Resources/Montserrat-Bold.ttf")
set_target_properties(DriftloomFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

juce_add_console_app(DriftloomHost PRODUCT_NAME "DriftloomHost")
juce_generate_juce_header(DriftloomHost)

target_sources(DriftloomHost PRIVATE
    main.cpp
    "${DRIFTLOOM_ROOT}/Source/PluginProcessor.cpp"
    "${DRIFTLOOM_ROOT}/Source/PluginEditor.cpp")

target_include_directories(DriftloomHost PRIVATE "${DRIFTLOOM_ROOT}/Source")

target_compile_definitions(DriftloomHost PRIVATE
    JucePlugin_Name="Driftloom"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(DriftloomHost PRIVATE
    DriftloomFonts
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
