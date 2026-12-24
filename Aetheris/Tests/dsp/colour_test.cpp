// g++ -O2 -std=c++17 -I../../Source colour_test.cpp -o colour_test && ./colour_test
#include "Space.h"
#include "Tone.h"
#include <cstdio>
using namespace aetheris;

static int fails = 0;
static void check(bool ok, const char* name) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name); if (!ok) ++fails; }
static const double sr = 48000.0, twoPi = 6.283185307179586;

// Level of one frequency in a signal, dB.
static double at(const std::vector<double>& x, double hz)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < x.size(); ++i) { re += x[i] * std::cos(twoPi * hz * i / sr); im += x[i] * std::sin(twoPi * hz * i / sr); }
    return 20 * std::log10(2 * std::sqrt(re * re + im * im) / x.size() + 1e-12);
}

struct Out { std::vector<double> near, send; bool untouched = true, silentSend = true; };

static Out tone(double glow, double edge, double hz, bool bursts = false)
{
    Tone t; t.prepare(sr); t.reset(glow, edge);
    Out o;
    for (int i = 0; i < 96000; ++i)
    {
        const double env = bursts ? ((i % 12000) < 2400 ? 1.0 : 0.05) : 1.0;
        const float x = static_cast<float>(0.2 * env * std::sin(twoPi * hz * i / sr));
        const float in[2] = { x, x };
        float n[2], b[2], s[2];
        t.process(in, n, b, s);
        o.untouched = o.untouched && n[0] == x && b[0] == x;
        o.silentSend = o.silentSend && s[0] == 0.0f;
        if (i >= 48000) { o.near.push_back(n[0]); o.send.push_back(s[0]); }
    }
    return o;
}

static double decay(double glow, double body, double lowHz, double highHz)
{
    Space s; s.prepare(sr); s.setColour(glow, body); s.reset(7, 0.72);
    std::vector<double> ir(static_cast<size_t>(sr * 12));
    OnePole h1, h2, l1, l2;
    h1.setCutoff(lowHz, sr); h2.setCutoff(lowHz, sr); l1.setCutoff(highHz, sr); l2.setCutoff(highHz, sr);
    for (size_t i = 0; i < ir.size(); ++i)
    {
        float l, r;
        s.process(i == 0 ? 0.5f : 0.0f, i == 0 ? 0.5f : 0.0f, l, r);
        float x = l - h1.process(l);
        x -= h2.process(x);
        ir[i] = l2.process(l1.process(x));
    }
    std::vector<double> sum(ir.size() + 1, 0.0);
    for (size_t i = ir.size(); i-- > 0;) sum[i] = sum[i + 1] + ir[i] * ir[i];
    double t5 = 0, t25 = 0;
    for (size_t i = 0; i < ir.size(); ++i)
    {
        const double db = 10 * std::log10(sum[i] / sum[0] + 1e-30);
        if (t5 == 0 && db <= -5) t5 = i / sr;
        if (db <= -25) { t25 = i / sr; break; }
    }
    return 3 * (t25 - t5);
}

int main()
{
    const auto centre = tone(0.5, 0.5, 5000);
    check(centre.untouched && centre.silentSend, "12 o'clock: near path untouched, sends exactly zero");

    std::printf("Air shelf at 12 kHz: %.1f, %.1f dB (7 and 5 o'clock)\n", at(tone(0.1, 0.5, 12000).near, 12000) - 20 * std::log10(0.2),
                at(tone(0.9, 0.5, 12000).near, 12000) - 20 * std::log10(0.2));

    // Shimmer: 500 Hz fits the 60 ms grain exactly, so it comes out as one clean tone at 1 kHz.
    const double source = 20 * std::log10(0.2);
    for (double knob : { 0.8, 0.9, 1.0 })
    {
        const double octave = at(tone(knob, 0.5, 500).send, 1000) - source;
        std::printf("GLOW knob %.2f: octave into the space %.1f dB against the source\n", knob, octave);
        if (knob < shimmerStart) check(shimmerGain(knob) == 0.0, "no shimmer at or below 3 o'clock");
    }
    check(at(tone(1.0, 0.5, 500).send, 1000) - source > -14.0, "shimmer is an octave up at about -11 dB");

    for (double edge : { 0.0, 0.1, 0.9, 1.0 })
    {
        const auto o = tone(0.5, edge, 1000, true);
        // Level of the first 20 ms of each burst against the source's.
        double out = 0, in = 0;
        for (int i = 0; i < 960; ++i)
        {
            const double x = 0.2 * std::sin(twoPi * 1000 * i / sr);
            out += o.near[static_cast<size_t>(i)] * o.near[static_cast<size_t>(i)]; in += x * x;
        }
        std::printf("EDGE knob %.1f: attack level %+.1f dB\n", edge, 10 * std::log10(out / in));
    }

    std::printf("Exciter into the space, 5 kHz source: %.1f dB against the source at 5 o'clock\n",
                at(tone(0.9, 0.5, 5000).send, 5000) - 20 * std::log10(0.2));

    std::printf("Decay with DISTANCE at about 3 o'clock, seconds (low 80-200 Hz, top 6-9 kHz):\n");
    for (double k : { 0.1, 0.5, 0.9 })
        std::printf("  BODY %.1f: low %.1f    GLOW %.1f: top %.1f\n", k, decay(0.5, k, 80, 200), k, decay(k, 0.5, 6000, 9000));

    // Everything at the end of its travel, full-scale noise.
    Space s; s.prepare(sr); s.setColour(1, 1); s.reset(7, 1.0);
    Rng rng(5); float peak = 0, last = 0; bool finite = true;
    for (int i = 0; i < 48000 * 60; ++i)
    {
        float l, r;
        s.process(static_cast<float>(2 * rng.uniform() - 1), static_cast<float>(2 * rng.uniform() - 1), l, r);
        finite = finite && std::isfinite(l); peak = std::max(peak, std::abs(l));
    }
    for (int i = 0; i < 48000 * 120; ++i) { float l, r; s.process(0, 0, l, r); if (i > 48000 * 119) last = std::max(last, std::abs(l)); }
    std::printf("max setting: peak %.2f, after 2 minutes of silence %.6f\n", peak, last);
    check(finite && peak < 8 && last < 0.01f, "stable and dies away");
    std::printf("FAILS: %d\n", fails);
    return fails ? 1 : 0;
}
