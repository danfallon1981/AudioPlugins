cmake_minimum_required(VERSION 3.22)
project(CalderaHost VERSION 0.1.0)

# Test host: runs the real CalderaAudioProcessor and editor inside a console
# app, so the plugin can be checked without a DAW. Expected layout:
#   AUDIOPLUGINS/JUCE
#   AUDIOPLUGINS/Caldera/Tests/host   (this folder)
set(CALDERA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

add_subdirectory("${CALDERA_ROOT}/../JUCE" JUCE)

juce_add_binary_data(CalderaFonts SOURCES
    "${CALDERA_ROOT}/Resources/Montserrat-Regular.ttf"
    "${CALDERA_ROOT}/Resources/Montserrat-Bold.ttf")
set_target_properties(CalderaFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

juce_add_console_app(CalderaHost PRODUCT_NAME "CalderaHost")
juce_generate_juce_header(CalderaHost)

target_sources(CalderaHost PRIVATE
    main.cpp
    "${CALDERA_ROOT}/Source/PluginProcessor.cpp"
    "${CALDERA_ROOT}/Source/PluginEditor.cpp")

target_include_directories(CalderaHost PRIVATE "${CALDERA_ROOT}/Source")

target_compile_definitions(CalderaHost PRIVATE
    JucePlugin_Name="Caldera"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(CalderaHost PRIVATE
    CalderaFonts
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
