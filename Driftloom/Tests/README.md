# Driftloom tests

Two kinds, both runnable without a DAW. Run them before handing over any change.

## 1. DSP tests (standard library only, seconds to build)

    cd Tests/dsp
    g++ -std=c++17 -O2 -o travel_test travel_test.cpp && ./travel_test                        # the knob travel curve
    g++ -std=c++17 -O2 -o organicmod_test organicmod_test.cpp && ./organicmod_test   # random sources, bounds, repeatability
    g++ -std=c++17 -O2 -o wander_test wander_test.cpp && ./wander_test               # pitch, excursion cap, spectrum, latency (about 1 minute)
    g++ -std=c++17 -O2 -o tremor_test tremor_test.cpp && ./tremor_test               # level, stereo, timing, pitch guard, sag, latency (about 1 minute)
    g++ -std=c++17 -O2 -o age_test age_test.cpp && ./age_test                        # response, harmonics, width, softening, aliasing (about 30 seconds)
    g++ -std=c++17 -O2 -o echo_test echo_test.cpp && ./echo_test                      # time, level, feedback, darkening, stability, glide, pitch, bleed (about 2 minutes)
    g++ -std=c++17 -O2 -o dust_test dust_test.cpp && ./dust_test                      # level, colour, ticks, pops, gate, repeatability (about 1 minute)
    g++ -std=c++17 -O2 -o pace_test pace_test.cpp && ./pace_test                      # slew feel, sizes kept, repeat spacing, no drift (about 1 minute)
    g++ -std=c++17 -O2 -o influence_test influence_test.cpp && ./influence_test      # the matrix and its twelve hooks (about 6 minutes)

Each prints one line per check and ends with FAILS: 0 when everything passes.

## 2. Host tests (the real plugin class, long first build)

    cmake -S Tests/host -B Tests/host/build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build Tests/host/build
    Tests/host/build/DriftloomHost_artefacts/Release/DriftloomHost            # all checks
    ... DriftloomHost snapshot out.png                                       # renders the editor to a PNG

Expected layout: AUDIOPLUGINS/JUCE and AUDIOPLUGINS/Driftloom.
On Linux install: libasound2-dev libxext-dev libxinerama-dev libxrandr-dev
libxcursor-dev libxi-dev libfontconfig1-dev libfreetype-dev libx11-dev.
Builds can exceed a 300 second command limit: run detached with
`setsid nohup sh -c '... ; echo done > done.flag' &` and poll for the flag.
If a build dies partway, run the same build command again; Ninja resumes.

Host checks are lettered in main.cpp. Checks J and K print information only.
Test measurements assume default knob positions unless a test sets them.
