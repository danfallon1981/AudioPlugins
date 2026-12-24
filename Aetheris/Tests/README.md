# Aetheris tests (stages 1 to 8)

DSP (from Tests/dsp):
    g++ -O2 -std=c++17 -I../../Source space_test.cpp -o space_test && ./space_test

DSP tidal engine: the same command with tide_test.cpp.
DSP GLOW, BODY, EDGE: the same command with colour_test.cpp.
DSP LUMINANCE: the same command with luminance_test.cpp.
DSP FRAGMENTS: the same command with fragments_test.cpp.

Host, the real plugin class (from Tests/host):
    cmake -S . -B Build -DCMAKE_BUILD_TYPE=Release
    cmake --build Build
    then run AetherisHost, or: AetherisHost snapshot window.png
