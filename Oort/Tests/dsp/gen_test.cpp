#include "../../Source/Generator.h"
#include <cstdio>
#include <random>
#include <vector>
#include <complex>
using namespace oort;

static double goertzel(const std::vector<float>& x, double f, double fs)
{
    double c = 0, s = 0; const double w = 2 * 3.14159265358979 * f / fs;
    for (size_t i = 0; i < x.size(); ++i) { c += x[i] * std::cos(w * i); s += x[i] * std::sin(w * i); }
    return std::sqrt(c * c + s * s) * 2.0 / x.size();
}

int main()
{
    const double fs = 48000;
    int fails = 0;

    // 1. Pitch accuracy: sine carrier and sine modulator in unison, plain mix
    {
        AnalogPair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 130.81f; p.morph = 1.f; p.scan = 1.f; g.setParameters(p);
        std::vector<float> y(48000); for (auto& v : y) v = g.process();
        double best = 0, bf = 0; for (double f = 100; f < 200; f += 0.05) { double m = goertzel(y, f, fs); if (m > best) { best = m; bf = f; } }
        std::printf("1. pitch: asked 130.81 Hz, measured %.2f Hz, level %.2f\n", bf, best);
        if (std::abs(bf - 130.81) > 0.2) ++fails;
    }
    // 2. SPAN: +12 semitones = modulator one octave up, so energy at 261.6 Hz and 130.8 Hz
    {
        AnalogPair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 130.81f; p.morph = 1.f; p.scan = 1.f;
        // span knob for +12 st: 24*x^2 = 12 -> x = 0.7071 -> knob = 0.5 + 0.5*0.7071
        p.span = 0.5f + 0.5f * 0.70711f; g.setParameters(p);
        std::vector<float> y(96000); for (auto& v : y) v = g.process();
        std::vector<float> z(y.begin() + 48000, y.end());
        std::printf("2. span +12 st: carrier %.3f, modulator at 261.6 Hz %.3f (both should be present)\n", goertzel(z, 130.81, fs), goertzel(z, 261.62, fs));
    }
    // 3. Ring mod: warp full clockwise, unison sines => product has energy at 2f and ~0 at f
    {
        AnalogPair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 200.f; p.morph = 1.f; p.scan = 1.f; p.warp = 1.f; g.setParameters(p);
        std::vector<float> y(96000); for (auto& v : y) v = g.process();
        std::vector<float> z(y.begin() + 48000, y.end());
        std::printf("3. ring mod (unison): at 200 Hz %.3f, at 400 Hz %.3f (400 should dominate)\n", goertzel(z, 200, fs), goertzel(z, 400, fs));
    }
    // 4. Exponential FM changes the spectrum
    {
        AnalogPair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 200.f; p.morph = 1.f; p.scan = 1.f; p.span = 0.5f + 0.5f * 0.5f; p.warp = 0.f; g.setParameters(p);
        std::vector<float> y(96000); for (auto& v : y) v = g.process();
        std::vector<float> z(y.begin() + 48000, y.end());
        double side = 0; for (int k = 1; k <= 10; ++k) side += goertzel(z, 200.0 * k, fs);
        std::printf("4. exponential FM: summed harmonic energy 200..2000 Hz = %.3f (sine alone would be ~0.4)\n", side);
    }
    // 5. Stress: random settings and pitches, check for NaN and level
    {
        std::mt19937 rng(3); std::uniform_real_distribution<float> u(0.f, 1.f);
        float worst = 0; bool bad = false; int runs = 0;
        for (double rate : { 44100.0, 96000.0 })
        for (int t = 0; t < 150; ++t)
        {
            AnalogPair g; g.prepare(rate); AnalogPairParams p;
            p.baseHz = 20.f * std::pow(600.f, u(rng)); p.warp = u(rng); p.span = u(rng); p.morph = u(rng); p.scan = u(rng);
            if (t % 5 == 0) p.warp = 0.f; if (t % 7 == 0) p.warp = 1.f;
            g.setParameters(p);
            for (int i = 0; i < (int)rate; ++i)
            {
                if (i % 2048 == 0) { p.warp = u(rng); p.span = u(rng); p.baseHz *= (u(rng) > 0.5f ? 1.5f : 0.7f); p.baseHz = std::clamp(p.baseHz, 20.f, 12000.f); g.setParameters(p); }
                float v = g.process(); if (!std::isfinite(v)) bad = true; worst = std::max(worst, std::abs(v));
            }
            ++runs;
        }
        std::printf("5. oscillator stress: %d runs, worst peak %.3f, NaN %d\n", runs, worst, (int)bad);
        if (bad || worst > 1.6f) ++fails;
    }
    // 6. Filter response
    {
        auto gain = [&](float field, float fuse, double f) {
            StereoFilter flt; flt.prepare(fs); flt.setParameters(field, fuse); flt.reset();
            std::vector<float> y(48000);
            for (int i = 0; i < 48000; ++i) { float x = 0.5f * (float)std::sin(2 * 3.14159265358979 * f * i / fs); float l, r; flt.process(x, x, l, r); y[i] = l; }
            std::vector<float> z(y.begin() + 24000, y.end());
            return goertzel(z, f, fs) / 0.5;
        };
        std::printf("6. filter gain (1.0 = unchanged):\n");
        std::printf("   noon:            100 Hz %.3f  1 kHz %.3f  8 kHz %.3f\n", gain(0.5f, 0.5f, 100), gain(0.5f, 0.5f, 1000), gain(0.5f, 0.5f, 8000));
        std::printf("   field 0.25 (LP): 100 Hz %.3f  1 kHz %.3f  8 kHz %.3f\n", gain(0.25f, 0.5f, 100), gain(0.25f, 0.5f, 1000), gain(0.25f, 0.5f, 8000));
        std::printf("   field 0.75 (HP): 100 Hz %.3f  1 kHz %.3f  8 kHz %.3f\n", gain(0.75f, 0.5f, 100), gain(0.75f, 0.5f, 1000), gain(0.75f, 0.5f, 8000));
        float lpCut = 18000.f * std::pow(40.f / 18000.f, 0.5f);
        std::printf("   field 0.25 cutoff is %.0f Hz; with resonance 1.0 gain near it: %.2f\n", lpCut, gain(0.25f, 1.0f, lpCut));
    }
    // 7. Filter + chorus stress with noise
    {
        std::mt19937 rng(9); std::uniform_real_distribution<float> u(-1.f, 1.f), k(0.f, 1.f);
        float worst = 0; bool bad = false;
        for (double rate : { 44100.0, 96000.0 })
        {
            StereoFilter flt; flt.prepare(rate); StereoChorus ch; ch.prepare(rate);
            for (int i = 0; i < (int)(rate * 20); ++i)
            {
                if (i % 1024 == 0) { flt.setParameters(k(rng), k(rng)); ch.setMix(k(rng)); }
                float l, r, l2, r2; flt.process(0.5f * u(rng), 0.5f * u(rng), l, r); ch.process(l, r, l2, r2);
                if (!std::isfinite(l2) || !std::isfinite(r2)) bad = true; worst = std::max(worst, std::max(std::abs(l2), std::abs(r2)));
            }
        }
        std::printf("7. filter and chorus on noise with moving knobs: worst peak %.2f, NaN %d\n", worst, (int)bad);
        if (bad) ++fails;
    }
    std::printf("\nFAILS: %d\n", fails);
}
