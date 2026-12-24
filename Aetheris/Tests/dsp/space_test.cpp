// g++ -O2 -std=c++17 -I../../Source space_test.cpp -o space_test && ./space_test
#include "Space.h"
#include <cstdio>
#include <cstdlib>
using namespace aetheris;

static int fails = 0;
static void check(bool ok, const char* name) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name); if (!ok) ++fails; }

static double knobFor(double e)
{
    double lo = 0, hi = 1;
    for (int i = 0; i < 60; ++i) { const double m = 0.5 * (lo + hi); (signedTravel(m) < e ? lo : hi) = m; }
    return lo;
}

int main()
{
    const double sr = 48000.0;
    Space space;
    space.prepare(sr);

    std::printf("Travel: 0.6 -> %.3f, 0.8 -> %.3f, 1.0 -> %.3f\n", travel(0.6), travel(0.8), travel(1.0));

    // Decay time, measured 150 to 500 Hz (the top is set to decay faster), -5 to -25 dB slope.
    for (double knob : { 0.1, 0.5, knobFor(0.6), 0.9, 1.0 })
    {
        space.reset(7, knob);
        const double want = space.currentRt60();
        std::vector<double> ir(static_cast<size_t>(sr * std::max(2.0, want * 0.8)));
        OnePole h1, l1, l2;
        h1.setCutoff(150, sr); l1.setCutoff(500, sr); l2.setCutoff(500, sr);
        for (size_t i = 0; i < ir.size(); ++i)
        {
            float l, r;
            space.process(i == 0 ? 0.5f : 0.0f, i == 0 ? 0.5f : 0.0f, l, r);
            const float x = l - h1.process(l);
            ir[i] = l2.process(l1.process(x));
        }
        std::vector<double> s(ir.size() + 1, 0.0);
        for (size_t i = ir.size(); i-- > 0;) s[i] = s[i + 1] + ir[i] * ir[i];
        double t5 = 0, t25 = 0;
        for (size_t i = 0; i < ir.size(); ++i)
        {
            const double db = 10 * std::log10(s[i] / s[0] + 1e-30);
            if (t5 == 0 && db <= -5) t5 = i / sr;
            if (db <= -25) { t25 = i / sr; break; }
        }
        const double got = (t25 - t5) * 3.0;
        std::printf("knob %.2f  RT60 target %.2f s, measured %.2f s\n", knob, want, got);
        if (knob >= 0.5) check(std::abs(got / want - 1.0) < 0.15, "decay within 15%");
    }

    // Makeup: level of source plus space against the source, pink noise at -18 dBFS RMS.
    std::printf("Level added by the space, and error after makeup:\n");
    for (double e : { -1.25, -1.0, -0.5, 0.0, 0.5, 1.0, 1.25 })
    {
        space.reset(7, knobFor(e));
        Rng rng(3);
        double b0 = 0, b1 = 0, b2 = 0, in2 = 0, out2 = 0, sp2 = 0;
        const int total = static_cast<int>(sr * 40), skip = static_cast<int>(sr * 20);
        for (int i = 0; i < total; ++i)
        {
            const double w = rng.gaussian();
            b0 = 0.99765 * b0 + w * 0.0990460; b1 = 0.96300 * b1 + w * 0.2965164; b2 = 0.57000 * b2 + w * 1.0526913;
            const float x = static_cast<float>((b0 + b1 + b2 + w * 0.1848) * 0.041);
            float l, r;
            space.process(x, x, l, r);
            if (i >= skip) { sp2 += l * l + r * r; in2 += 2.0 * x * x; out2 += (x + l) * (x + l) + (x + r) * (x + r); }
        }
        const double added = 10 * std::log10(out2 / in2);
        std::printf("  space alone %.1f dB, target %.1f dB\n", 10 * std::log10(sp2 / in2), spaceSettings(e).levelDb);
        std::printf("  e %+.2f  input %.1f dBFS  added %+.2f dB  \n",
                    e, 10 * std::log10(in2 / (2.0 * (total - skip))), added);
    }

    // Silence in, exact silence out. Full-scale noise at maximum stays bounded.
    space.reset(7, 1.0);
    float peak = 0;
    for (int i = 0; i < 48000; ++i) { float l, r; space.process(0, 0, l, r); peak = std::max({ peak, std::abs(l), std::abs(r) }); }
    check(peak == 0.0f, "silence in gives exact silence");
    Rng rng(5);
    bool finite = true;
    for (int i = 0; i < 48000 * 60; ++i)
    {
        float l, r;
        space.process(static_cast<float>(2 * rng.uniform() - 1), static_cast<float>(2 * rng.uniform() - 1), l, r);
        finite = finite && std::isfinite(l) && std::isfinite(r);
        peak = std::max({ peak, std::abs(l), std::abs(r) });
    }
    std::printf("max setting, full-scale noise, 60 s: space peak %.2f (before the output soft clip)\n", peak);
    check(finite && peak < 8.0f, "stable");
    std::printf("FAILS: %d\n", fails);
    return fails ? 1 : 0;
}
