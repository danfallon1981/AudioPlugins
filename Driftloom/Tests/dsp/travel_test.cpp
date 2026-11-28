#include "../../Source/Travel.h"
#include <cstdio>

using namespace driftloom;

static int fails = 0;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

int main()
{
    char text[400];

    // 1. The four points the curve is built on.
    {
        const bool ok = std::abs(effectTravel(0.0)) < 1e-12 && std::abs(effectTravel(0.6) - 0.8) < 1e-12
                     && std::abs(effectTravel(0.8) - 1.0) < 1e-12 && std::abs(effectTravel(1.0) - 1.25) < 1e-12;
        std::snprintf(text, sizeof text,
            "1. Knob 0, 60, 80 and 100%% give effect travel %.4f, %.4f, %.4f, %.4f (want 0, 0.8, 1.0, 1.25)",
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

    // 3. Beyond the original end, sizes continue by a quarter of the centre-to-far distance.
    {
        const double a = travelSize(0.1, 1.0, 1.0), b = travelSize(0.1, 1.0, 1.25), c = travelSize(0.1, 1.0, 0.5);
        std::snprintf(text, sizeof text,
            "3. travelSize from 0.1 to 1.0: %.4f at the far end (want 1.0), %.4f at 1.25 (want 1.225), %.4f halfway (geometric, want 0.3162)", a, b, c);
        report(text, std::abs(a - 1.0) < 1e-12 && std::abs(b - 1.225) < 1e-12 && std::abs(c - 0.316227766) < 1e-6);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
