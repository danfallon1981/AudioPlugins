cmake_minimum_required(VERSION 3.22)
project(OortHost VERSION 0.1.0)

# Test host: runs the real OortAudioProcessor and editor inside a console app,
# so the plugin can be checked without a DAW. Expected layout:
#   AUDIOPLUGINS/JUCE
#   AUDIOPLUGINS/Oort/Tests/host   (this folder)
set(OORT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

add_subdirectory("${OORT_ROOT}/../JUCE" JUCE)

juce_add_binary_data(OortFonts SOURCES
    "${OORT_ROOT}/Resources/Montserrat-Regular.ttf"
    "${OORT_ROOT}/Resources/Montserrat-Bold.ttf")
set_target_properties(OortFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

juce_add_console_app(OortHost PRODUCT_NAME "OortHost")
juce_generate_juce_header(OortHost)

target_sources(OortHost PRIVATE
    main.cpp
    "${OORT_ROOT}/Source/PluginProcessor.cpp"
    "${OORT_ROOT}/Source/PluginEditor.cpp")

target_include_directories(OortHost PRIVATE "${OORT_ROOT}/Source")

target_compile_definitions(OortHost PRIVATE
    JucePlugin_Name="Oort"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(OortHost PRIVATE
    OortFonts
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
