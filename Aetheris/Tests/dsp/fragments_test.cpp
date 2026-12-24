// g++ -O2 -std=c++17 -I../../Source fragments_test.cpp -o frag && ./frag
#include "Fragments.h"
#include <cstdio>
using namespace aetheris;

static int fails = 0;
static void check(bool ok, const char* name) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name); if (!ok) ++fails; }

int main()
{
    const double sr = 48000.0;
    for (double amount : { 0.0, 0.25, 0.5, 1.0 })
    {
        Fragments f; f.prepare(sr); f.reset(5, amount);
        float peak = 0, step = 0, last = 0; bool zero = true;
        for (int i = 0; i < static_cast<int>(sr * 900); ++i)
        {
            const float x = static_cast<float>(0.25 * std::sin(6.283185307 * 220.0 * i / sr));
            const float in[2] = { x, x }; float out[2];
            f.process(in, 0.0, out);
            zero = zero && out[0] == 0.0f && out[1] == 0.0f;
            peak = std::max(peak, std::abs(out[0])); step = std::max(step, std::abs(out[0] - last)); last = out[0];
        }
        if (amount == 0.0) { check(zero, "0% is exactly silent"); continue; }
        const double rate = f.events() / 900.0, level = 20 * std::log10(peak / 0.25);
        std::printf("%3.0f%%: %.2f events a second (target %.2f), peak %.1f dB against input (target %.0f), largest step %.4f\n",
                    amount * 100, rate, Fragments::rateFor(amount), level, Fragments::levelDbFor(amount), step);
        check(std::abs(rate / Fragments::rateFor(amount) - 1.0) < 0.2, "event rate within 20%");
        check(level <= Fragments::levelDbFor(amount) + 0.1 && step < 0.02f, "level held, no clicks");
    }
    Fragments f; f.prepare(sr); f.reset(5, 1.0);
    float late = 0;
    for (int i = 0; i < static_cast<int>(sr * 30); ++i)
    {
        const float x = i < sr * 10 ? static_cast<float>(0.25 * std::sin(6.283185307 * 220.0 * i / sr)) : 0.0f;
        const float in[2] = { x, x }; float out[2];
        f.process(in, 0.0, out);
        if (i > sr * 11.5) late = std::max(late, std::abs(out[0]));
    }
    check(late == 0.0f, "no events once the input stops");
    std::printf("FAILS: %d\n", fails);
    return fails ? 1 : 0;
}
