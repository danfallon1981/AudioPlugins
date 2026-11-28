#include "../../Source/Generator.h"
#include "../../Source/ReflektaProcessor.h"
#include <cstdio>
#include <random>
#include <functional>
#include <chrono>
using namespace oort;

static double goertzel(const std::vector<float>& x, double f, double fs)
{
    double c = 0, s = 0; const double w = 2 * 3.14159265358979 * f / fs;
    for (size_t i = 0; i < x.size(); ++i) { c += x[i] * std::cos(w * i); s += x[i] * std::sin(w * i); }
    return std::sqrt(c * c + s * s) * 2.0 / x.size();
}

int main()
{
    const double fs = 48000; int fails = 0;
    auto settle = [&](WaveshapePair& g, int n, std::vector<float>* L, std::vector<float>* R, std::vector<float>* M) {
        for (int i = 0; i < n; ++i) { float l, r, m; g.process(l, r, m); if (L) L->push_back(l); if (R) R->push_back(r); if (M) M->push_back(m); }
    };

    // 1. Neutral settings: a clean sine at the root pitch
    {
        WaveshapePair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 220.f; p.warp = 0.5f; p.span = 0.5f; p.morph = 0.f; g.setParameters(p);
        std::vector<float> L, R; settle(g, 48000, nullptr, nullptr, nullptr); settle(g, 48000, &L, &R, nullptr);
        double f1 = goertzel(L, 220.0, fs), f2 = goertzel(L, 440.0, fs), f3 = goertzel(L, 660.0, fs);
        std::printf("1. neutral: 220 Hz %.3f, 2nd harmonic %.4f, 3rd %.4f (sine: only the first)\n", f1, f2, f3);
        if (!(f1 > 0.6 && f2 < 0.01 && f3 < 0.01)) ++fails;
    }
    // 2. MORPH at 1/3 with the plain set is saw-like: harmonic k about 1/k of the first
    {
        WaveshapePair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 220.f; p.morph = 1.f / 3.f; g.setParameters(p);
        std::vector<float> L; settle(g, 48000, nullptr, nullptr, nullptr); settle(g, 48000, &L, nullptr, nullptr);
        double h1 = goertzel(L, 220, fs), h2 = goertzel(L, 440, fs), h3 = goertzel(L, 660, fs), h4 = goertzel(L, 880, fs);
        std::printf("2. saw-like shape: harmonics relative to first: %.2f %.2f %.2f (want 0.50 0.33 0.25)\n", h2 / h1, h3 / h1, h4 / h1);
        if (!(std::abs(h2 / h1 - 0.5) < 0.05 && std::abs(h3 / h1 - 0.333) < 0.05)) ++fails;
    }
    // 3. SPAN +12 semitones moves the carrier up an octave
    {
        WaveshapePair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 150.f; p.span = 0.5f - 0.5f * 0.70711f; g.setParameters(p);
        std::vector<float> L; settle(g, 48000, nullptr, nullptr, nullptr); settle(g, 48000, &L, nullptr, nullptr);
        double best = 0, bf = 0; for (double f = 60; f < 90; f += 0.05) { double m = goertzel(L, f, fs); if (m > best) { best = m; bf = f; } }
        std::printf("3. span -12 st: carrier at %.2f Hz (want 75.00)\n", bf); if (std::abs(bf - 75.0) > 0.3) ++fails;
    }
    // 4. SPAN clockwise detunes left against right; counter-clockwise does not
    {
        for (float span : { 0.5f - 0.0f, 1.0f, 0.0f })
        {
            WaveshapePair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 200.f; p.span = span; g.setParameters(p);
            std::vector<float> L, R; settle(g, 48000, nullptr, nullptr, nullptr); settle(g, 96000, &L, &R, nullptr);
            auto peak = [&](const std::vector<float>& x, double lo, double hi) { double best = 0, bf = 0; for (double f = lo; f < hi; f += 0.05) { double m = goertzel(x, f, fs); if (m > best) { best = m; bf = f; } } return bf; };
            double expected = 200.0 * std::pow(2.0, 24.0 * ((2 * span - 1) * std::abs(2 * span - 1)) / 12.0);
            double fl = peak(L, expected * 0.8, expected * 1.2), fr = peak(R, expected * 0.8, expected * 1.2);
            std::printf("4. span %.1f: left %.2f Hz, right %.2f Hz (centre %.2f), difference %.2f cents\n", span, fl, fr, expected, 1200 * std::log2(fr / fl));
        }
    }
    // 5. Modulation: index grows both ways, and the two sides differ in character
    {
        for (float warp : { 0.5f, 0.2f, 0.8f, 0.0f, 1.0f })
        {
            WaveshapePair g; g.prepare(fs); AnalogPairParams p; p.baseHz = 220.f; p.warp = warp; g.setParameters(p);
            std::vector<float> L; settle(g, 48000, nullptr, nullptr, nullptr); settle(g, 48000, &L, nullptr, nullptr);
            double first = goertzel(L, 220, fs); double rest = 0; for (int k = 2; k <= 20; ++k) rest += goertzel(L, 220.0 * k, fs);
            std::printf("5. warp %.1f: first harmonic %.3f, harmonics 2..20 total %.3f\n", warp, first, rest);
        }
    }
    // 6. Stress: random settings, notes from very low to high
    {
        std::mt19937 rng(11); std::uniform_real_distribution<float> u(0.f, 1.f); bool bad = false; float worst = 0; int runs = 0;
        for (double rate : { 44100.0, 96000.0 }) for (int t = 0; t < 120; ++t)
        {
            WaveshapePair g; g.prepare(rate); AnalogPairParams p; p.baseHz = 20.f * std::pow(600.f, u(rng)); p.warp = u(rng); p.span = u(rng); p.morph = u(rng); p.scan = u(rng);
            if (t % 5 == 0) p.warp = 0.f; if (t % 7 == 0) p.warp = 1.f; g.setParameters(p);
            for (int i = 0; i < (int)rate; ++i)
            {
                if (i % 1500 == 0) { p.warp = u(rng); p.span = u(rng); p.morph = u(rng); p.scan = u(rng); p.baseHz = std::clamp(p.baseHz * (u(rng) > 0.5f ? 1.4f : 0.7f), 20.f, 12000.f); g.setParameters(p); }
                float l, r, m; g.process(l, r, m);
                if (!std::isfinite(l) || !std::isfinite(r) || !std::isfinite(m)) bad = true; worst = std::max(worst, std::max(std::abs(l), std::abs(r)));
            }
            ++runs;
        }
        std::printf("6. waveshaper stress: %d runs, worst peak %.3f, NaN %d\n", runs, worst, (int)bad); if (bad || worst > 1.0f) ++fails;
    }

    // ---------------- Reflekta ----------------
    auto render = [&](double rate, ProcessorParams p, int n, bool impulse, std::vector<float>* R = nullptr, std::function<float(int)> mod = nullptr) {
        ReflektaProcessor d; d.prepare(rate); d.setParameters(p); std::vector<float> L(n), RR(n);
        for (int i = 0; i < n; ++i) { float in = impulse ? (i == 10 ? 1.f : 0.f) : 0.f; d.processSample(in, 0.f, mod ? mod(i) : 0.f, L[i], RR[i]); }
        if (R) *R = RR; return L; };
    // 7. Delay mode: form 0, no feedback. TIME 0.5 -> 4 * 2^4 = 64 ms
    {
        ProcessorParams p; p.time = 0.5f; p.form = 0.f; p.feed = 0.5f;
        std::vector<float> R; auto L = render(fs, p, 20000, true, &R);
        int at = 0; float pk = 0; for (int i = 0; i < 20000; ++i) if (std::abs(L[i]) > pk) { pk = std::abs(L[i]); at = i; }
        float rm = 0; for (float v : R) rm = std::max(rm, std::abs(v));
        std::printf("7. reflekta delay mode: echo at %d samples (%.2f ms, want 64.00), level %.3f, right %.4f\n", at - 10, (at - 10) * 1000.0 / fs, pk, rm);
        if (!(at - 10 == 3072 && std::abs(pk - 1.0f) < 0.01f && rm < 1e-4f)) ++fails;
    }
    // 8. FORM smears a click into a cloud: peak falls, many more samples active
    for (float form : { 0.f, 0.5f, 1.f })
    {
        ProcessorParams p; p.time = 0.45f; p.form = form; p.feed = 0.1f;
        auto L = render(fs, p, 96000, true);
        float pk = 0; int active = 0; double e = 0; int total = 0;
        for (int i = 2600; i < 48000; ++i) { pk = std::max(pk, std::abs(L[i])); if (std::abs(L[i]) > 0.003f) ++active; e += L[i] * L[i]; ++total; }
        std::printf("8. reflekta form %.1f: peak %.3f, %5.1f%% of samples above -50 dB, crest %.1f\n", form, pk, 100.0 * active / total, pk / std::sqrt(e / total + 1e-12));
    }
    // 9. Audio-rate modulation changes the sound and stays bounded
    {
        ProcessorParams p; p.time = 0.4f; p.form = 0.3f; p.feed = 0.3f; p.audioMod = 1.f;
        auto L = render(fs, p, 48000, true, nullptr, [&](int i) { return (float)std::sin(2 * 3.14159265358979 * 300.0 * i / fs); });
        ProcessorParams q = p; q.audioMod = 0.f; auto L0 = render(fs, q, 48000, true);
        double diff = 0; float pk = 0; for (int i = 0; i < 48000; ++i) { diff += std::abs(L[i] - L0[i]); pk = std::max(pk, std::abs(L[i])); }
        std::printf("9. audio-rate modulation: output differs by %.2f total, peak %.3f %s\n", diff, pk, (diff > 1.0 && pk < 1.5f) ? "OK" : "FAIL"); if (!(diff > 1.0 && pk < 1.5f)) ++fails;
    }
    // 10. Shifter in the loop climbs +64 Hz per repeat
    {
        ProcessorParams p; p.time = 0.4f; p.form = 0.f; p.feed = 0.25f; p.cell = 0.7f;
        const double rep = 4.0 * std::exp2(8.0 * 0.4) / 1000.0;
        ReflektaProcessor d; d.prepare(fs); d.setParameters(p); std::vector<float> L(96000);
        for (int i = 0; i < 96000; ++i) { float in = i < 4800 ? 0.5f * (float)std::sin(2 * 3.14159265358979 * 1000.0 * i / fs) : 0.f; float r; d.processSample(in, 0.f, 0.f, L[i], r); }
        std::printf("10. reflekta shifter in loop, repeat spacing %.1f ms: ", rep * 1000);
        for (int k = 1; k <= 5; ++k)
        {
            int start = (int)(k * rep * fs) + 400; double best = 0, bf = 0;
            for (double f = 900; f < 1500; f += 2) { double c = 0, s = 0; for (int i = 0; i < 3000; ++i) { double ph = 2 * 3.14159265358979 * f * i / fs; c += L[start + i] * std::cos(ph); s += L[start + i] * std::sin(ph); } double m = c * c + s * s; if (m > best) { best = m; bf = f; } }
            std::printf(" %.0f", bf);
        }
        std::printf(" Hz\n");
    }
    // 11. Stability over random settings and rates
    {
        std::mt19937 rng(13); std::uniform_real_distribution<float> k(0.f, 1.f), nz(-1.f, 1.f); bool bad = false; float worst = 0; int runs = 0;
        const float edge[] = { 0.f, 0.5f, 1.f };
        auto knob = [&]() { return (rng() % 3 == 0) ? edge[rng() % 3] : k(rng); };
        for (double rate : { 44100.0, 96000.0 }) for (int t = 0; t < 40; ++t)
        {
            ProcessorParams p; p.time = knob(); p.form = knob(); p.feed = knob(); p.cell = knob(); p.seed = knob(); p.audioMod = knob();
            ReflektaProcessor d; d.prepare(rate); d.setParameters(p);
            for (int i = 0; i < (int)(rate * 3); ++i)
            {
                if (i % 4096 == 0) { p.time = knob(); p.form = knob(); p.seed = knob(); d.setParameters(p); }
                float in = (i < (int)rate) ? 0.5f * nz(rng) : 0.f; float l, r; d.processSample(in, in * 0.8f, (float)std::sin(i * 0.31), l, r);
                if (!std::isfinite(l) || !std::isfinite(r)) bad = true; worst = std::max(worst, std::max(std::abs(l), std::abs(r)));
            }
            ++runs;
        }
        std::printf("11. reflekta stress: %d runs, worst peak %.3f, NaN %d\n", runs, worst, (int)bad); if (bad || worst > 4.0f) ++fails;
    }
    // 12. CPU
    {
        ProcessorParams p; p.form = 1.f; p.feed = 0.9f; p.cell = 0.7f; p.seed = 0.4f; p.audioMod = 0.5f;
        ReflektaProcessor d; d.prepare(48000); d.setParameters(p); WaveshapePair g; g.prepare(48000); AnalogPairParams gp; g.setParameters(gp);
        float l, r, m, acc = 0; const int n = 48000 * 10;
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) { g.process(l, r, m); d.processSample(l, r, m, l, r); acc += l; }
        double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("12. CPU: waveshaper pair plus reflekta, 10 s at 48 kHz in %.2f s = %.1f%% of one core (acc %.1f)\n", sec, 100.0 * sec / 10.0, acc);
    }
    std::printf("\nFAILS: %d\n", fails);
}
