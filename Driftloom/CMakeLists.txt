cmake_minimum_required(VERSION 3.22)

project(Driftloom VERSION 0.1.0)

# Find JUCE (sits next to this folder, same as Oort and Fluxion)
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE"
    JUCE
)

# Stereo effect, no MIDI. Ableton sends the track audio into the main input bus.
juce_add_plugin(Driftloom
    COMPANY_NAME "phreaddee"
    BUNDLE_ID "audio.phreaddee.driftloom"

    PLUGIN_MANUFACTURER_CODE Phre
    PLUGIN_CODE Drft

    PRODUCT_NAME "Driftloom"

    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE

    EDITOR_WANTS_KEYBOARD_FOCUS FALSE

    COPY_PLUGIN_AFTER_BUILD TRUE

    VST3_CATEGORIES Fx Modulation

    FORMATS VST3
)

juce_generate_juce_header(Driftloom)

# Fonts are compiled into the plugin so it needs nothing installed.
juce_add_binary_data(DriftloomFonts
    SOURCES
        Resources/Montserrat-Regular.ttf
        Resources/Montserrat-Bold.ttf
)

set_target_properties(DriftloomFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(Driftloom
    PRIVATE
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
        Source/DspCommon.h
        Source/OrganicMod.h
        Source/Wander.h
        Source/Tremor.h
        Source/Age.h
        Source/Echo.h
        Source/Dust.h
        Source/Pace.h
        Source/Travel.h
        Source/Influence.h
)

target_compile_definitions(Driftloom
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Driftloom
    PRIVATE
        DriftloomFonts
        juce::juce_audio_utils

    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
