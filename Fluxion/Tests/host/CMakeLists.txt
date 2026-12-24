cmake_minimum_required(VERSION 3.22)
project(FluxionHost VERSION 0.1.0)

# Test host: runs the real FluxionAudioProcessor and editor inside a console
# app, so the plugin can be checked without a DAW. Expected layout:
#   AUDIOPLUGINS/JUCE
#   AUDIOPLUGINS/Fluxion/Tests/host   (this folder)
set(FLUXION_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

add_subdirectory("${FLUXION_ROOT}/../JUCE" JUCE)

juce_add_binary_data(FluxionFonts SOURCES
    "${FLUXION_ROOT}/Resources/Montserrat-Regular.ttf"
    "${FLUXION_ROOT}/Resources/Montserrat-Bold.ttf")
set_target_properties(FluxionFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

juce_add_console_app(FluxionHost PRODUCT_NAME "FluxionHost")
juce_generate_juce_header(FluxionHost)

target_sources(FluxionHost PRIVATE
    main.cpp
    "${FLUXION_ROOT}/Source/PluginProcessor.cpp"
    "${FLUXION_ROOT}/Source/PluginEditor.cpp")

target_include_directories(FluxionHost PRIVATE "${FLUXION_ROOT}/Source")

target_compile_definitions(FluxionHost PRIVATE
    JucePlugin_Name="Fluxion"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(FluxionHost PRIVATE
    FluxionFonts
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
