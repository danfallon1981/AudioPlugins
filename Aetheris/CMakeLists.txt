cmake_minimum_required(VERSION 3.22)

project(Aetheris VERSION 0.1.0)

# Find JUCE (sits next to this folder)
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE"
    JUCE
)

# Stereo effect, no MIDI. Ableton sends the track audio into the main input bus.
juce_add_plugin(Aetheris
    COMPANY_NAME "phreaddee"
    BUNDLE_ID "audio.phreaddee.aetheris"

    PLUGIN_MANUFACTURER_CODE Phre
    PLUGIN_CODE Aeth

    PRODUCT_NAME "Aetheris"

    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE

    EDITOR_WANTS_KEYBOARD_FOCUS FALSE

    COPY_PLUGIN_AFTER_BUILD TRUE

    VST3_CATEGORIES Fx Reverb Spatial

    FORMATS VST3
)

juce_generate_juce_header(Aetheris)

# Fonts are compiled into the plugin so it needs nothing installed.
juce_add_binary_data(AetherisFonts
    SOURCES
        Resources/Montserrat-Regular.ttf
        Resources/Montserrat-Bold.ttf
)

set_target_properties(AetherisFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(Aetheris
    PRIVATE
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
        Source/DspCommon.h
        Source/Travel.h
        Source/Space.h
        Source/Movement.h
        Source/Tide.h
        Source/Tone.h
        Source/Gestures.h
        Source/Luminance.h
        Source/Fragments.h
        Source/Phase.h
        Source/PhaseDial.h
        Source/Oversampler.h
        Source/OrganicMod.h
)

target_compile_definitions(Aetheris
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Aetheris
    PRIVATE
        AetherisFonts
        juce::juce_audio_utils

    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
