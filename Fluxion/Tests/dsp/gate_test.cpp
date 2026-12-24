// Tests for Gate.h. Standard library only.
// Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/Gate.h"
#include <cstdio>
#include <vector>

using namespace fluxion;

static int fails = 0;

static void check(const char* label, bool ok, const char* detail = "")
{
    std::printf("%-70s %s %s\n", label, ok ? "OK  " : "FAIL", detail);

    if (! ok)
        ++fails;
}

static const double fs = 48000.0;
static const double period = 2400.0;                 // samples per cycle in these tests: 20 cycles per second

int main()
{
    char text[256];

    // 1. Depth: 0 at 12 o'clock, about 10% at a quarter of the travel, 1 at the ends, symmetric, rising.
    {
        bool ok = Gate::depthFromKnob(0.5) == 0.0 && std::abs(Gate::depthFromKnob(0.0) - 1.0) < 1.0e-12
               && std::abs(Gate::depthFromKnob(1.0) - 1.0) < 1.0e-12;
        const double quarter = Gate::depthFromKnob(0.625);
        ok = ok && std::abs(quarter - 0.1) < 0.005 && std::abs(Gate::depthFromKnob(0.375) - quarter) < 1.0e-12;

        double previous = -1.0;

        for (int k = 500; k <= 1000; ++k)
        {
            const double d = Gate::depthFromKnob(k / 1000.0);
            ok = ok && d >= previous;
            previous = d;
        }

        std::snprintf(text, sizeof text, "(25%% of travel gives %.3f)", quarter);
        check("1. depth: 0 at centre, 10% at a quarter of the travel, 100% at the ends", ok, text);
    }

    // 2. At 12 o'clock the gain is exactly 1, on every sample, with the phase running.
    {
        Gate gate;
        gate.prepare(fs);
        gate.setBlock(true, 0.3, 1.0 / period, 0.5);
        bool ok = true;

        for (long n = 0; n < 2000000; ++n)
            ok = ok && gate.next() == 1.0f;

        check("2. Gate at 12 o'clock: exactly 1.0 on 2 million samples", ok);
    }

    // 3. Square gate at full depth: open for the first half, closed for the second, mean about 0.5.
    {
        Gate gate;
        gate.prepare(fs);
        gate.setBlock(true, 0.0, 1.0 / period, 0.0);

        // Let the depth rise (20 ms), then look at 10 cycles.
        for (int n = 0; n < 4800; ++n)
            gate.next();

        double sum = 0.0;
        bool openOk = true, closedOk = true;
        long count = 0;
        double largestStep = 0.0;
        float previous = -1.0f;

        for (long n = 0; n < static_cast<long>(10 * period); ++n)
        {
            const double phase = std::fmod(static_cast<double>(n + 4800), period) / period;
            const float g = gate.next();
            sum += g;
            ++count;
            if (previous >= 0.0f)
                largestStep = std::max(largestStep, static_cast<double>(std::abs(g - previous)));

            previous = g;

            // Away from the edges: a 2 ms edge needs about 15 ms to settle to 0.001.
            if (phase > 0.3 && phase < 0.48)
                openOk = openOk && g > 0.99f;

            if (phase > 0.8 && phase < 0.98)
                closedOk = closedOk && g < 0.01f;
        }

        const double mean = sum / static_cast<double>(count);
        const double edge = 1.0 - std::exp(-1.0 / (0.002 * fs));

        std::snprintf(text, sizeof text, "(mean %.3f, largest step %.4f per sample, a 2 ms edge allows %.4f)", mean, largestStep, edge);
        check("3. square gate: open then closed, mean 0.5, edges no faster than 2 ms", openOk && closedOk && std::abs(mean - 0.5) < 0.02 && largestStep <= edge * 1.03, text);
    }

    // 4. Sine gate at full depth: full at the start of the cycle, lowest at the middle, mean 0.5.
    {
        Gate gate;
        gate.prepare(fs);
        gate.setBlock(true, 0.0, 1.0 / period, 1.0);

        for (int n = 0; n < 4800; ++n)
            gate.next();

        double sum = 0.0, low = 1.0, high = 0.0;
        long count = 0;

        for (long n = 0; n < static_cast<long>(10 * period); ++n)
        {
            const float g = gate.next();
            sum += g;
            ++count;
            low = std::min(low, static_cast<double>(g));
            high = std::max(high, static_cast<double>(g));
        }

        const double mean = sum / static_cast<double>(count);

        std::snprintf(text, sizeof text, "(low %.3f, high %.3f, mean %.3f)", low, high, mean);
        check("4. sine gate: swings between 0 and 1, mean 0.5", low < 0.03 && high > 0.97 && std::abs(mean - 0.5) < 0.02, text);
    }

    // 5. Locked to the position: setting the phase puts the gate where the host says.
    {
        auto gainAfter = [&](double phase)
        {
            Gate gate;
            gate.prepare(fs);
            gate.setBlock(true, phase, 1.0 / period, 0.0);

            // Reach full depth with the phase held, then jump to the phase under test.
            for (int n = 0; n < 9600; ++n)
                gate.next();

            gate.setBlock(true, phase, 1.0 / period, 0.0);

            float g = 0.0f;

            for (int n = 0; n < 480; ++n)       // 10 ms, enough for the edge to settle
                g = gate.next();

            return g;
        };

        // A phase of 0.2 is in the open half, 0.7 in the closed half (still inside after 10 ms of travel).
        const bool ok = gainAfter(0.1) > 0.99f && gainAfter(0.7) < 0.01f && gainAfter(0.1 + 7.0) > 0.99f && gainAfter(0.7 - 3.0) < 0.01f;

        check("5. the gate follows the host position (phase set per block, wraps by whole cycles)", ok);
    }

    // 6. The cycle length is exact: edges fall every 2400 samples for 100 cycles with no drift.
    {
        Gate gate;
        gate.prepare(fs);
        gate.setBlock(true, 0.0, 1.0 / period, 0.0);

        for (int n = 0; n < 9600; ++n)
            gate.next();

        std::vector<long> falling;
        float previous = gate.next();

        for (long n = 0; n < static_cast<long>(100 * period); ++n)
        {
            const float g = gate.next();

            if (previous >= 0.5f && g < 0.5f)
                falling.push_back(n);

            previous = g;
        }

        bool ok = falling.size() >= 98;
        long worst = 0;

        for (size_t i = 1; i < falling.size(); ++i)
            worst = std::max(worst, std::labs((falling[i] - falling[i - 1]) - static_cast<long>(period)));

        ok = ok && worst <= 1;
        std::snprintf(text, sizeof text, "(%zu closing edges, worst spacing error %ld samples)", falling.size(), worst);
        check("6. cycle length is exact over 100 cycles", ok, text);
    }

    // 7. Moving the knob never steps: depth glides over about 20 ms.
    {
        Gate gate;
        gate.prepare(fs);
        gate.setBlock(true, 0.6, 1.0 / period, 0.5);      // in the closed half, so depth shows at once

        for (int n = 0; n < 4800; ++n)
            gate.next();

        gate.setBlock(false, 0.0, 1.0 / period, 0.0);     // jump from open to full depth

        float previous = gate.next();
        double largest = 0.0;

        for (int n = 0; n < 4800; ++n)
        {
            const float g = gate.next();
            largest = std::max(largest, static_cast<double>(std::abs(g - previous)));
            previous = g;
        }

        // The depth smoother and the edge smoother together: no step above 0.01 per sample.
        std::snprintf(text, sizeof text, "(largest step %.4f)", largest);
        check("7. a jump of the knob from centre to the end glides: no step above 0.011", largest < 0.011, text);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
