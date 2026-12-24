cmake_minimum_required(VERSION 3.22)

project(Fluxion VERSION 0.1.0)

# Find JUCE (sits next to this folder, same as Oort, Driftloom and Caldera)
add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE"
    JUCE
)

# Stereo effect, no MIDI. Ableton sends the track audio into the main input bus.
juce_add_plugin(Fluxion
    COMPANY_NAME "phreaddee"
    BUNDLE_ID "audio.phreaddee.fluxion"

    PLUGIN_MANUFACTURER_CODE Phre
    PLUGIN_CODE Flxn

    PRODUCT_NAME "Fluxion"

    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE

    EDITOR_WANTS_KEYBOARD_FOCUS FALSE

    COPY_PLUGIN_AFTER_BUILD TRUE

    VST3_CATEGORIES Fx Delay

    FORMATS VST3
)

juce_generate_juce_header(Fluxion)

# Fonts are compiled into the plugin so it needs nothing installed.
juce_add_binary_data(FluxionFonts
    SOURCES
        Resources/Montserrat-Regular.ttf
        Resources/Montserrat-Bold.ttf
)

set_target_properties(FluxionFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(Fluxion
    PRIVATE
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
        Source/DspCommon.h
        Source/HostClock.h
        Source/Delay.h
        Source/Chains.h
        Source/Wander.h
        Source/Diffuse.h
        Source/Loop.h
        Source/LayerStage.h
        Source/Hold.h
        Source/Gate.h
        Source/OrganicMod.h
        Source/Oversampler.h
        Source/Crossover.h
)

target_compile_definitions(Fluxion
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Fluxion
    PRIVATE
        FluxionFonts
        juce::juce_audio_utils

    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
