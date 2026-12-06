#include "../../Source/Travel.h"
#include <cstdio>

using namespace caldera;

static int fails = 0;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

// Driftloom's curve, rebuilt here so the two can be compared.
static double driftloomTravel(double knobTravel)
{
    constexpr double x[4] = { 0.0, 0.6, 0.8, 1.0 };
    constexpr double y[4] = { 0.0, 0.8, 1.0, 1.25 };
    constexpr double m[4] = { 1.3333333333333333, 1.1428571428571428, 1.1111111111111112, 1.25 };

    const double k = std::max(0.0, std::min(1.0, knobTravel));
    const int i = k < 0.6 ? 0 : (k < 0.8 ? 1 : 2);
    const double h = x[i + 1] - x[i];
    const double t = (k - x[i]) / h;
    const double t2 = t * t, t3 = t2 * t;

    return (2.0 * t3 - 3.0 * t2 + 1.0) * y[i] + (t3 - 2.0 * t2 + t) * h * m[i]
         + (-2.0 * t3 + 3.0 * t2) * y[i + 1] + (t3 - t2) * h * m[i + 1];
}

int main()
{
    char text[400];

    // 1. The four points the curve is built on.
    {
        const bool ok = std::abs(effectTravel(0.0)) < 1e-12 && std::abs(effectTravel(0.6) - 0.8) < 1e-12
                     && std::abs(effectTravel(0.8) - 1.0) < 1e-12 && std::abs(effectTravel(1.0) - 1.30) < 1e-12;
        std::snprintf(text, sizeof text,
            "1. Knob 0, 60, 80 and 100%% give effect travel %.4f, %.4f, %.4f, %.4f (want 0, 0.8, 1.0, 1.30)",
            effectTravel(0.0), effectTravel(0.6), effectTravel(0.8), effectTravel(1.0));
        report(text, ok);
    }

    // 2. Always rising, and smooth: the slope changes gently, so there is no kink to feel in the knob.
    {
        bool rising = true;
        double worstSlopeStep = 0, lowest = 1e9, highest = 0, last = effectTravel(0.0), lastSlope = 0;

        for (int i = 1; i <= 1000; ++i)
        {
            const double v = effectTravel(i / 1000.0);
            const double slope = (v - last) * 1000.0;

            rising = rising && v > last;
            lowest = std::min(lowest, slope);
            highest = std::max(highest, slope);

            if (i > 1)
                worstSlopeStep = std::max(worstSlopeStep, std::abs(slope - lastSlope));

            last = v;
            lastSlope = slope;
        }

        std::snprintf(text, sizeof text,
            "2. Rising everywhere %d. Slope between %.2f and %.2f, largest change of slope per 0.001 of knob %.4f (want under 0.01)",
            rising, lowest, highest, worstSlopeStep);
        report(text, rising && worstSlopeStep < 0.01);
    }

    // 3. Identical to Driftloom's curve up to 60% of turn, close to it from 60% to 80%.
    {
        double worstLow = 0, worstMid = 0;

        for (int i = 0; i <= 600; ++i)
            worstLow = std::max(worstLow, std::abs(effectTravel(i / 1000.0) - driftloomTravel(i / 1000.0)));

        for (int i = 600; i <= 800; ++i)
            worstMid = std::max(worstMid, std::abs(effectTravel(i / 1000.0) - driftloomTravel(i / 1000.0)));

        std::snprintf(text, sizeof text,
            "3. Against Driftloom's curve: largest difference %.2e up to 60%% of turn (want 0), %.4f from 60%% to 80%% (want under 0.01)",
            worstLow, worstMid);
        report(text, worstLow < 1e-12 && worstMid < 0.01);
    }

    // 4. Beyond the designed far end, sizes continue by 30% of the centre-to-far distance.
    {
        const double a = travelSize(0.1, 1.0, 1.0), b = travelSize(0.1, 1.0, 1.30), c = travelSize(0.1, 1.0, 0.5);
        std::snprintf(text, sizeof text,
            "4. travelSize from 0.1 to 1.0: %.4f at the far end (want 1.0), %.4f at 1.30 (want 1.27), %.4f halfway (geometric, want 0.3162)", a, b, c);
        report(text, std::abs(a - 1.0) < 1e-12 && std::abs(b - 1.27) < 1e-12 && std::abs(c - 0.316227766) < 1e-6);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
