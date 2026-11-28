cmake_minimum_required(VERSION 3.22)

project(Oort VERSION 0.1.0)

# Find JUCE (sits next to this folder, same as Fluxion)
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE"
    JUCE
)

# Instrument with MIDI input. Ableton sends the "Audio From" track
# into the main input bus, as the sidechain test showed.
juce_add_plugin(Oort
    COMPANY_NAME "phreaddee"
    BUNDLE_ID "audio.phreaddee.oort"

    PLUGIN_MANUFACTURER_CODE Phre
    PLUGIN_CODE Oort

    PRODUCT_NAME "Oort"

    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE

    EDITOR_WANTS_KEYBOARD_FOCUS FALSE

    COPY_PLUGIN_AFTER_BUILD TRUE

    FORMATS VST3
)

juce_generate_juce_header(Oort)

# Fonts are compiled into the plugin so it needs nothing installed.
juce_add_binary_data(OortFonts
    SOURCES
        Resources/Montserrat-Regular.ttf
        Resources/Montserrat-Bold.ttf
)

set_target_properties(OortFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(Oort
    PRIVATE
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/DungeonProcessor.h
        Source/Generator.h
        Source/PluginEditor.h
        Source/PluginEditor.cpp
)

target_compile_definitions(Oort
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Oort
    PRIVATE
        OortFonts
        juce::juce_audio_utils

    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
