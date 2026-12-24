// g++ -O2 -std=c++17 -I../../Source tide_test.cpp -o tide_test && ./tide_test
#include "Space.h"
#include "Movement.h"
#include "Tide.h"
#include <cstdio>
using namespace aetheris;

static int fails = 0;
static void check(bool ok, const char* name) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name); if (!ok) ++fails; }

int main()
{
    const double sr = 48000.0;
    Tide tide;
    tide.prepare(sr);

    for (double knob : { 0.1, 0.5, 0.9 })
    {
        tide.reset(11, knob);
        const double depth = tide.depth();
        const int total = static_cast<int>(sr * 1800);       // 30 simulated minutes, silent input
        double last = 0, step = 0, low = 9, high = -9, sum = 0, cycleStart = 0, shortest = 1e9, longest = 0, previous = -1;
        int stage = tide.currentStage(), cycles = 0;
        bool same = false, inRange = true;
        for (int i = 0; i < total; ++i)
        {
            const double v = tide.process(0, 0);
            if (i > 0) step = std::max(step, std::abs(v - last));
            last = v; low = std::min(low, v); high = std::max(high, v); sum += v;
            if (i % 32 == 0 && tide.currentStage() != stage)
            {
                stage = tide.currentStage();
                static const double mean[4] = { 18, 8, 24, 12 };
                const double r = tide.stageSeconds() / (mean[stage] * tide.cycleSeconds() / 62.0);
                inRange = inRange && r > 0.6499 && r < 1.3501;
                if (stage == Tide::Rise)
                {
                    const double length = i / sr - cycleStart;
                    cycleStart = i / sr; ++cycles;
                    shortest = std::min(shortest, length); longest = std::max(longest, length);
                    same = same || std::abs(length - previous) < 0.001;
                    previous = length;
                }
            }
        }
        std::printf("TIDE knob %.1f: depth %.2f, %d cycles in 30 min, %.0f to %.0f s, swing %+.2f to %+.2f, mean %+.3f\n",
                    knob, depth, cycles, shortest, longest, low, high, sum / total);
        check(!same && inRange, "no two cycles alike, stage lengths within 35%");
        check(step < 0.001, "no jumps in the swing");
    }

    // What the swing does to the two layers, measured against a noise source at 12 o'clock FLOW and DISTANCE.
    for (double swing : { -0.45, 0.0, 0.45, -1.0, 1.0 })
    {
        Space space; Movement move;
        space.prepare(sr); move.prepare(sr);
        space.setTide(swing); move.setTide(swing);
        space.reset(3, 0.5); move.reset(3, 0.5);
        Rng rng(4);
        double in2 = 0, s2 = 0, m2 = 0;
        for (int i = 0; i < static_cast<int>(sr * 60); ++i)
        {
            const float x = static_cast<float>(0.2 * (2 * rng.uniform() - 1));
            float a, b, c, d;
            move.process(x, x, a, b);
            space.process(x, x, c, d);
            if (i > sr * 10) { in2 += x * x; m2 += a * a; s2 += c * c; }
        }
        std::printf("swing %+.2f: space %.1f dB, movement %.1f dB against source\n",
                    swing, 10 * std::log10(s2 / in2), 10 * std::log10(m2 / in2));
    }
    std::printf("FAILS: %d\n", fails);
    return fails ? 1 : 0;
}
