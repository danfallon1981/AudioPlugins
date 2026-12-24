# Fluxion tests

Layout expected on disk:

    AUDIOPLUGINS/JUCE
    AUDIOPLUGINS/Fluxion

## Standalone DSP tests (Tests/dsp)

Standard library only. Each ends with `FAILS: 0` when everything passes. From Tests/dsp:

    g++ -std=c++17 -O2 -o hostclock_test hostclock_test.cpp && ./hostclock_test
    g++ -std=c++17 -O2 -o delay_test delay_test.cpp && ./delay_test
    g++ -std=c++17 -O2 -o chains_test chains_test.cpp && ./chains_test
    g++ -std=c++17 -O2 -o gate_test gate_test.cpp && ./gate_test
    g++ -std=c++17 -O2 -o wander_test wander_test.cpp && ./wander_test
    g++ -std=c++17 -O2 -o diffuse_test diffuse_test.cpp && ./diffuse_test
    g++ -std=c++17 -O2 -o loop_test loop_test.cpp && ./loop_test
    g++ -std=c++17 -O2 -o hold_test hold_test.cpp && ./hold_test
    g++ -std=c++17 -O2 -o organicmod_test organicmod_test.cpp && ./organicmod_test

| Test | Covers |
| --- | --- |
| hostclock_test.cpp | The 17 Grid positions and lengths (dotted values between), bars in 3/4 and 7/8, MS mode, folding to 16 s, next-boundary maths (16200 cases), the fallback clock, host stop and tempo change |
| delay_test.cpp | First repeat on the sample, feedback ratio, ENERGY mapping, 60 s of full-scale noise, silence, the 80 ms crossfade, the glide, clamping, equal-power mix, the feedback path, ping-pong, the analogue stage (bypass at tiny drive, even harmonics, aliasing against the plain curve) |
| chains_test.cpp | Orbit and Complexity mappings, the octave table, chain levels and Q, the band-pass shape, chain times and folding, the five-chain bank: which echoes sound and when, which band is fastest on each side, stability at the feedback cap, Presence and Character in the bank, sweeps |
| gate_test.cpp | Depth curve, exactly 1.0 at 12 o'clock, square and sine shapes, host-locked phase, exact cycle length, edges no faster than 2 ms |
| wander_test.cpp | Depths, exactly zero timing at centre, one hour at the right end (pitch change at most 3 cents, mean zero, offset under 6 ms), timbre limits, no repeating cycle, seeds, 1 kHz tone through the bank, stability at the cap |
| diffuse_test.cpp | Allpass (plain delay at gain 0, unit energy), the stage flat at 12 o'clock, gain never above 0 dB at 54 settings, left and right behaviour, spread widths, repeats on the Grid within 1.5 ms, first echo untouched, stability at the cap, silence |
| loop_test.cpp | The state machine and its timing (start and stop on the boundary samples), the four bar limit, replacement, cancelling, CLEAR and its fade, feedback and ping-pong, Diffuse alignment, short loops, volume |
| hold_test.cpp | Retroactive capture (the last division before the press, exact, from the press), 2 ms fade in and 50 ms fade out, Hold Length mapping and period, the capture never changed by the knob, a smooth seam at every length, the three sources, short and long captures, release and press again, the stages, silence |
| organicmod_test.cpp | The organic motion toolkit, copied from Caldera. Not used until Stage 3 |

## Host test (Tests/host)

A console app that runs the real FluxionAudioProcessor and editor. Type, from Tests/host:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ./build/FluxionHost_artefacts/Release/FluxionHost

Checks A to UU (with L2): parameters and defaults, bus layout and latency, silence, first echo timing (no host, Sync, MS,
all seventeen Grid positions, a 3/4 host at 90 BPM), MIX 0% and 50%, 60 s of full-scale noise at maximum Energy,
sweeps, block size independence, sample rates, state and offline repeatability, seeds, value text, meters,
editor size, tempo change, every parameter swept with every layer playing (NN), switches thrown at random (OO), 20 and 300 BPM at every Grid position (PP), block sizes 1, 7 and 4096 and an empty buffer (QQ), 44.1 to 192 kHz with memory per instance (RR), random transport stops, jumps and tempo changes (SS), denormal cost (TT), the centre state (UU), Complexity and Orbit through the plugin, crossing 12 o'clock, Presence, Character, Gate, Wander, Diffuse and the Loop (Sync, MS, Pre, Post, CLEAR, limit, replacement), the Hold (Sync, MS, source, release) and both mix switches through the plugin, CPU.

`FluxionHost snapshot out.png` renders the editor to a PNG. On Linux without a display use `xvfb-run -a`.

`FluxionHost soak [seconds per rate] [seed]` is a long run with everything moving at once at 44.1, 48 and 96 kHz: random block sizes (1 to 2048), every knob jumping, every switch thrown, input that changes between silence, noise, tones, clicks, DC with noise, square waves and full-scale noise, and a host with random tempo, signature, stops and jumps. It then checks 100 s of decaying silence. It passes when nothing is non-finite, nothing exceeds 1.0, the 5 s average stays under 0.2 and the tail is under 1e-3. Run it detached; 150 s per rate takes about a minute.

Full builds take several minutes, so run them detached and poll.
