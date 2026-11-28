# Oort tests

Two kinds, both runnable without a DAW. Run them before handing over any change.

## 1. DSP tests (standard library only, seconds to build)

    cd Tests/dsp
    g++ -std=c++17 -O2 -o behaviour behaviour.cpp && ./behaviour      # dungeon: echo timing, shifter in loop, CPU
    g++ -std=c++17 -O3 -march=native -o stress stress.cpp && ./stress  # dungeon stability (slow, run detached)
    g++ -std=c++17 -O2 -o gen_test gen_test.cpp && ./gen_test          # A1B1 oscillators, filter, chorus
    g++ -std=c++17 -O2 -o a1b2_test a1b2_test.cpp && ./a1b2_test       # A1B2 waveshaper and reflekta processor
    g++ -std=c++17 -O2 -o cluster_test cluster_test.cpp && ./cluster_test  # A1B3 cluster bank
    g++ -std=c++17 -O2 -o env_test env_test.cpp && ./env_test          # ADSR and sub oscillator

Each prints one line per check and ends with FAILS: 0 when everything passes.

## 2. Host tests (the real plugin class, about 5 minutes for the first build)

    cmake -S Tests/host -B Tests/host/build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build Tests/host/build
    Tests/host/build/OortHost_artefacts/Release/OortHost            # all checks
    ... OortHost snapshot out.png                                    # renders the editor to a PNG
    ... OortHost notes                                               # settled level of every note 48..84
    ... OortHost fixes                                               # comb-filter note dips and what restores them

On Linux install: libasound2-dev libxext-dev libxinerama-dev libxrandr-dev
libxcursor-dev libxi-dev libfontconfig1-dev libfreetype-dev libx11-dev.
Builds can exceed a 300 second command limit: run detached with
`setsid nohup sh -c '... ; echo done > done.flag' &` and poll for the flag.
If a build dies partway, run the same build command again; Ninja resumes.

Host checks are lettered in main.cpp (A to Z3, E2 to E4, G random stress).
Test measurements assume default knob positions unless a test sets them.
