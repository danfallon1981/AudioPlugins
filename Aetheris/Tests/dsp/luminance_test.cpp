// g++ -O2 -std=c++17 -I../../Source luminance_test.cpp -o lum && ./lum
#include "Luminance.h"
#include <cstdio>
using namespace aetheris;

static int fails = 0;
static void check(bool ok, const char* name) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name); if (!ok) ++fails; }

int main()
{
    const double sr = 48000.0;
    for (double amount : { 0.0, 0.25, 0.5, 1.0 })
    {
        Luminance lum; lum.prepare(sr); lum.reset(5, amount);
        Rng rng(2);
        double in2 = 0, out2 = 0, wi = 0, wo = 0, worst = -200, low = 1e9, high = 0;
        int above = 0, count = 0; bool zero = true;
        for (int i = 0; i < static_cast<int>(sr * 300); ++i)
        {
            const double hz = (i / 48000) % 2 ? 165.0 : 110.0;                       // saw bass plus a little noise
            const float x = static_cast<float>(0.2 * (2 * std::fmod(i * hz / sr, 1.0) - 1) + 0.03 * (2 * rng.uniform() - 1));
            const float in[2] = { x, x }; float out[2];
            lum.process(in, out);
            zero = zero && out[0] == 0.0f && out[1] == 0.0f;
            in2 += x * x; out2 += 0.5 * (out[0] * out[0] + out[1] * out[1]); wi += x * x; wo += 0.5 * (out[0] * out[0] + out[1] * out[1]);
            if (i % 4800 == 4799) { if (i > sr) worst = std::max(worst, 10 * std::log10(wo / wi + 1e-30)); wi = wo = 0; }
            if (amount > 0 && i % 4800 == 0 && i > sr) { const double f = lum.targetHz(); low = std::min(low, f); high = std::max(high, f); above += f >= 1000; ++count; }
        }
        if (amount == 0.0) { check(zero, "0% is exactly silent"); continue; }
        std::printf("%3.0f%%: layer %.1f dB against source, loudest 100 ms %.1f dB, target %.0f to %.0f Hz, above 1 kHz %d%% of the time\n",
                    amount * 100, 10 * std::log10(out2 / in2), worst, low, high, 100 * above / count);
        check(worst <= (amount > 0.5 ? -1.0 : -4.5), "layer stays under its ceiling");
    }
    Luminance lum; lum.prepare(sr); lum.reset(5, 1.0);
    Rng rng(9); float peak = 0; bool finite = true;
    for (int i = 0; i < 48000 * 60; ++i)
    {
        const float in[2] = { static_cast<float>(2 * rng.uniform() - 1), static_cast<float>(2 * rng.uniform() - 1) }; float out[2];
        lum.process(in, out);
        finite = finite && std::isfinite(out[0]); peak = std::max(peak, std::abs(out[0]));
    }
    check(finite && peak < 2.0f, "stable on full-scale noise");
    std::printf("FAILS: %d\n", fails);
    return fails ? 1 : 0;
}
