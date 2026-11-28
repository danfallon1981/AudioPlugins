#include "../../Source/DungeonProcessor.h"
#include <cstdio>
#include <random>
#include <vector>

struct Result { float peak; bool bad; float tailRms; };

Result run(double fs, oort::DungeonParams p, bool noise, float seconds, float sweep)
{
    oort::DungeonProcessor d;
    d.prepare(fs);
    std::mt19937 rng(1);
    std::uniform_real_distribution<float> u(-1.f, 1.f);
    const int n = (int)(fs * seconds);
    float peak = 0; bool bad = false; double tail = 0; int tailN = 0;
    for (int i = 0; i < n; ++i)
    {
        // knobs move around during the run when sweep > 0
        if ((i % 512) == 0 && sweep > 0)
        {
            float ph = (float)i / (float)fs;
            oort::DungeonParams q = p;
            q.time = 0.5f + 0.5f * std::sin(ph * 0.7f * sweep);
            q.form = 0.5f + 0.5f * std::sin(ph * 0.45f * sweep + 1.f);
            q.seed = 0.5f + 0.5f * std::sin(ph * 0.3f * sweep + 2.f);
            q.cell = 0.5f + 0.5f * std::sin(ph * 1.1f * sweep);
            q.feed = 0.5f + 0.5f * std::sin(ph * 0.6f * sweep + 3.f);
            d.setParameters(q);
        }
        else if (i == 0) d.setParameters(p);

        float in = 0;
        if (noise) in = (i < (int)(fs * 1.0)) ? 0.5f * u(rng) : 0.0f;   // 1 s of noise, then silence
        else in = (i == 100) ? 1.0f : 0.0f;                            // impulse
        float l, r;
        d.processSample(in, in * 0.8f, l, r);
        if (!std::isfinite(l) || !std::isfinite(r)) bad = true;
        peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
        if (i > n - (int)fs) { tail += l * l + r * r; ++tailN; }
    }
    return { peak, bad, (float)std::sqrt(tail / std::max(tailN, 1)) };
}

int main()
{
    int fails = 0;
    std::mt19937 pick(7);
    std::uniform_real_distribution<float> k(0.f, 1.f);
    const float edge[] = { 0.f, 0.5f, 1.f };
    auto knob = [&]() { return (pick() % 3 == 0) ? edge[pick() % 3] : k(pick); };
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf("--- %.0f Hz ---\n", fs);
        float worst = 0; int count = 0;
        const int trials = (fs > 50000.0) ? 40 : 70;
        for (int t = 0; t < trials; ++t)
        {
            oort::DungeonParams p; p.form = knob(); p.feed = knob(); p.cell = knob(); p.seed = knob(); p.time = knob();
            auto r = run(fs, p, true, 3.0f, 0.f);
            ++count; worst = std::max(worst, r.peak);
            if (r.bad || r.peak > 1.5f) { ++fails; std::printf("FAIL form %.2f feed %.2f cell %.2f seed %.2f time %.2f peak %.2f bad %d\n", p.form, p.feed, p.cell, p.seed, p.time, r.peak, (int)r.bad); }
        }
        std::printf("%d random settings, worst peak %.3f\n", count, worst);
        float worstSweep = 0; bool anyBad = false;
        for (float feed : { 0.0f, 1.0f })
        {
            oort::DungeonParams p; p.feed = feed; p.form = 1.f; p.cell = 0.7f;
            auto r = run(fs, p, true, 20.0f, 6.f);
            worstSweep = std::max(worstSweep, r.peak); anyBad |= r.bad;
        }
        std::printf("20 s knob sweeps at extreme feedback: peak %.3f, bad %d\n", worstSweep, (int)anyBad);
        if (anyBad || worstSweep > 1.5f) ++fails;
        std::fflush(stdout);
    }
    std::printf("\nTOTAL FAILS: %d\n", fails);
    return fails != 0;
}
