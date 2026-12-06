# Caldera tests

Two kinds, both runnable without a DAW. Run them before handing over any change.
This is the shell, the Simmer core, both sides of Pressure, Heat and Mass, and Vent with Redux, so only the parts that exist are tested. Each module adds its own test file as it is built.

## 1. DSP tests (standard library only, seconds to build)

    cd Tests/dsp
    g++ -std=c++17 -O2 -o travel_test travel_test.cpp && ./travel_test                        # the knob travel curve, 30% headroom
    g++ -std=c++17 -O2 -o organicmod_test organicmod_test.cpp && ./organicmod_test   # random sources, bounds, repeatability
    g++ -std=c++17 -O2 -o simmer_test simmer_test.cpp && ./simmer_test                      # 4x oversampler, Heat, Pressure, makeup gain (about 20 s)
    g++ -std=c++17 -O2 -o pressure_test pressure_test.cpp && ./pressure_test                # Pressure's two sides: mapping, compressor, folder, clipper, makeup table (about 1 min)
    g++ -std=c++17 -O2 -o heat_test heat_test.cpp && ./heat_test                            # Heat's two sides, the three-band split, the makeup table check (about 1 min)
    g++ -std=c++17 -O2 -o mass_test mass_test.cpp && ./mass_test                            # Mass's two sides: mapping, response, dip, saturator, mono, compressor, wander, makeup (about 4 min)
    g++ -std=c++17 -O2 -o redux_test redux_test.cpp && ./redux_test                          # Vent and Redux: gate, depth, quantiser, states, tap, level, silence (about 1.5 min)
    g++ -std=c++17 -O2 -o influence_test influence_test.cpp && ./influence_test            # the twelve strengths and all twelve hooks: zero, size, bounds, smoothness, level (about 4 minutes)
    g++ -std=c++17 -O2 -o definition_test definition_test.cpp && ./definition_test          # how far each knob takes the sound from Simmer, level matched (prints a table, about 2 min)
    g++ -std=c++17 -O2 -o makeup_table makeup_table.cpp && ./makeup_table 5                 # one Mass slab of the makeup table; run 0 to 10 and paste them into Source/Makeup.h (about 3 min each)

Each prints one line per check and ends with FAILS: 0 when everything passes.

## 2. Host tests (the real plugin class, long first build)

    cmake -S Tests/host -B Tests/host/build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build Tests/host/build
    Tests/host/build/CalderaHost_artefacts/Release/CalderaHost            # all checks
    ... CalderaHost snapshot out.png                                       # renders the editor to a PNG

Expected layout: AUDIOPLUGINS/JUCE and AUDIOPLUGINS/Caldera.
On Linux install: libasound2-dev libxext-dev libxinerama-dev libxrandr-dev
libxcursor-dev libxi-dev libfontconfig1-dev libfreetype-dev libx11-dev.
Builds can exceed a 300 second command limit: run detached with
`setsid nohup sh -c '... ; echo done > done.flag' &` and poll for the flag.
If a build dies partway, run the same build command again; Ninja resumes.

Host checks are lettered in main.cpp (A to AA): parameters and defaults, bus layout and latency,
the Simmer harmonics through the plugin, MIX at 0%, 50% and 100%, INPUT and OUTPUT trims, silence in and out,
full-scale noise at 16 corner settings, knob sweeps without clicks, block size independence,
sample rates 44.1 to 96 kHz, state round trip and offline repeatability, new seed per instance,
value text, meters, editor size, the MASS, PRESSURE and HEAT knobs on pink noise, a PRESSURE sweep, Fracture's and Erosion's seed behaviour, Vent and Redux, all-corner stability, the hooks into Mass (Y), Heat (Z) and Pressure (AA), CPU.

A change to MIX, INPUT or OUTPUT glides over 20 to 30 ms, so tests that change one compare after the first 0.2 s.

Whenever Pressure, Heat or the oversampler changes (the table was regenerated with all twelve hooks on 6 December 2026), regenerate the makeup table (`./makeup_table 0` to `./makeup_table 10`), paste the eleven slabs into Makeup.h and rerun, because the table is measured through the whole chain.
