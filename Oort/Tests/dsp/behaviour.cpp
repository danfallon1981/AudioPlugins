#include "../../Source/DungeonProcessor.h"
#include <chrono>
#include <cstdio>
#include <vector>
#include <fstream>

using namespace oort;

static std::vector<float> render(double fs, DungeonParams p, int n, bool sine, int sineLen, float freq, std::vector<float>* rightOut = nullptr)
{
    DungeonProcessor d; d.prepare(fs); d.setParameters(p);
    std::vector<float> L(n), R(n);
    for (int i = 0; i < n; ++i)
    {
        float in = 0;
        if (sine) in = (i < sineLen) ? 0.5f * (float)std::sin(2 * 3.14159265358979 * freq * i / fs) : 0.f;
        else in = (i == 10) ? 1.f : 0.f;
        d.processSample(in, 0.f, L[i], R[i]);
    }
    if (rightOut) *rightOut = R;
    return L;
}

int main()
{
    const double fs = 48000;
    // 1. Delay mode: time 0.5 = 80 ms, no feedback, form 0, seed 0
    {
        DungeonParams p; p.time = 0.5f; p.form = 0.f; p.feed = 0.5f; p.seed = 0.f;
        std::vector<float> R; auto L = render(fs, p, 20000, false, 0, 0, &R);
        int peakAt = 0; float peak = 0; for (int i = 0; i < (int)L.size(); ++i) if (std::abs(L[i]) > peak) { peak = std::abs(L[i]); peakAt = i; }
        float rmax = 0; for (float v : R) rmax = std::max(rmax, std::abs(v));
        std::printf("1. delay mode: echo at %d samples (%.2f ms), level %.3f, right channel peak %.4f (expected ~3840 samples, 80 ms, level 1.0, right 0)\n",
                    peakAt - 10, (peakAt - 10) * 1000.0 / fs, peak, rmax);
    }
    // 2. Echo repeats with feedback, form 0
    {
        DungeonParams p; p.time = 0.5f; p.form = 0.f; p.feed = 0.25f; p.seed = 0.f;
        auto L = render(fs, p, 48000, false, 0, 0);
        std::printf("2. repeats (feed 0.25):");
        for (int k = 1; k <= 6; ++k)
        {
            float m = 0; for (int i = 10 + k * 3840 - 5; i < 10 + k * 3840 + 5; ++i) m = std::max(m, std::abs(L[i]));
            std::printf(" %.3f", m);
        }
        std::printf("   (each should fall by roughly the feedback gain, ~0.58 less damping)\n");
    }
    // 3. Echo density vs FORM: count samples above -50 dB in 0.2 .. 1.0 s window
    for (float form : { 0.f, 0.25f, 0.5f, 0.75f, 1.f })
    {
        DungeonParams p; p.time = 0.4f; p.form = form; p.feed = 0.2f; p.seed = 0.f;
        auto L = render(fs, p, 96000, false, 0, 0);
        int active = 0, total = 0; double e = 0;
        for (int i = 9600; i < 48000; ++i) { ++total; if (std::abs(L[i]) > 0.0032f) ++active; e += L[i] * L[i]; }
        // crest factor as a measure of spikiness
        float pk = 0; for (int i = 9600; i < 48000; ++i) pk = std::max(pk, std::abs(L[i]));
        std::printf("3. form %.2f: %5.1f%% of samples active, crest %.1f\n", form, 100.0 * active / total, pk / std::sqrt(e / total + 1e-12));
    }
    // 4. Shifter in the loop: 1 kHz burst, cell 0.7 -> +64 Hz per repeat
    {
        DungeonParams p; p.time = 0.4f; p.form = 0.f; p.feed = 0.25f; p.cell = 0.7f;  // 80 ms * 2^... time 0.4 = 5*2^3.2=46 ms
        const double repeatSeconds = 5.0 * std::exp2(8.0 * 0.4) / 1000.0;
        auto L = render(fs, p, 48000 * 2, true, 4800, 1000.0);
        std::printf("4. shifter in loop, repeat spacing %.1f ms; dominant frequency of each repeat:\n   ", repeatSeconds * 1000);
        for (int k = 1; k <= 6; ++k)
        {
            int start = (int)((k * repeatSeconds + 0.0) * fs) + 400; int len = 4000;
            // find freq by scanning DFT bins of 1 Hz resolution near 1000..1500 using Goertzel
            double best = 0, bestF = 0;
            for (double f = 900; f < 1600; f += 2)
            {
                double c = 0, s = 0;
                for (int i = 0; i < len; ++i) { double ph = 2 * 3.14159265358979 * f * i / fs; c += L[start + i] * std::cos(ph); s += L[start + i] * std::sin(ph); }
                double m = c * c + s * s; if (m > best) { best = m; bestF = f; }
            }
            std::printf(" %.0f Hz", bestF);
        }
        std::printf("\n   (should climb by about +64 Hz per repeat)\n");
    }
    // 5. CPU
    {
        DungeonParams p; p.form = 1.f; p.feed = 0.9f; p.cell = 0.7f; p.seed = 0.4f;
        DungeonProcessor d; d.prepare(48000); d.setParameters(p);
        const int n = 48000 * 20; float l, r; float acc = 0;
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) { d.processSample((i & 63) ? 0.f : 0.3f, 0.1f, l, r); acc += l; }
        auto t1 = std::chrono::steady_clock::now();
        double sec = std::chrono::duration<double>(t1 - t0).count();
        std::printf("5. CPU: 20 s of stereo audio at 48 kHz in %.2f s = %.1f%% of one core here (acc %.2f)\n", sec, 100.0 * sec / 20.0, acc);
    }
}
