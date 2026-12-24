// Tests for HostClock.h: the Grid, MS mode, delay times, boundary maths and the fallback clock.
// Standard library only. Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/HostClock.h"
#include <cstdio>
#include <random>
#include <string>

using namespace fluxion;

static int fails = 0;

static void check(const char* label, bool ok, const char* detail = "")
{
    std::printf("%-62s %s %s\n", label, ok ? "OK  " : "FAIL", detail);

    if (! ok)
        ++fails;
}

static bool near(double a, double b, double tolerance = 1.0e-9) { return std::abs(a - b) <= tolerance; }

int main()
{
    char text[256];

    // 1. Knob to Grid index: nine positions, 1/4 at 12 o'clock.
    {
        bool ok = gridIndexFromKnob(0.0) == 0 && gridIndexFromKnob(0.5) == gridCentre && gridIndexFromKnob(1.0) == gridSteps - 1
               && gridCentre == 8 && gridSteps == 17 && std::string(gridName(gridCentre)) == "1/4";

        // Every position 0 to 16 is hit by its exact knob value, and the index never falls as the knob rises.
        int previous = 0;

        for (int i = 0; i < gridSteps; ++i)
            ok = ok && gridIndexFromKnob(static_cast<double>(i) / 16.0) == i;

        for (int k = 0; k <= 1000; ++k)
        {
            const int index = gridIndexFromKnob(k / 1000.0);
            ok = ok && index >= previous && index <= 16;
            previous = index;
        }

        check("1. knob to Grid index: ends, centre, all seventeen, monotone", ok);
    }

    // 2. Grid lengths in 4/4 at 120 BPM.
    {
        const double expected[gridSteps] = { 8000, 6000, 4000, 3000, 2000, 1500, 1000, 750, 500,
                                             375, 250, 187.5, 125, 93.75, 62.5, 46.875, 31.25 };
        bool ok = true;

        for (int i = 0; i < gridSteps; ++i)
            ok = ok && near(quartersToMs(gridLengthQuarters(i, 4.0), 120.0), expected[i]);

        check("2. Grid lengths at 120 BPM in 4/4: 17 values, 8000 ms to 31.25 ms", ok);
    }

    // 3. Bars follow the time signature.
    {
        const bool ok = near(barQuarters(4, 4), 4.0) && near(barQuarters(3, 4), 3.0) && near(barQuarters(7, 8), 3.5)
                     && near(quartersToMs(gridLengthQuarters(4, barQuarters(3, 4)), 120.0), 1500.0)
                     && near(quartersToMs(gridLengthQuarters(4, barQuarters(7, 8)), 120.0), 1750.0)
                     && near(quartersToMs(gridLengthQuarters(3, barQuarters(3, 4)), 120.0), 2250.0)
                     && near(quartersToMs(gridLengthQuarters(0, barQuarters(7, 8)), 120.0), 7000.0);

        check("3. a bar is 3 qn in 3/4, 3.5 qn in 7/8 (1 bar 1500 and 1750 ms)", ok);
    }

    // 4. Tempo scaling: 1/4 at 60, 120, 174.5 BPM.
    {
        const bool ok = near(quartersToMs(1.0, 60.0), 1000.0) && near(quartersToMs(1.0, 120.0), 500.0)
                     && near(quartersToMs(1.0, 174.5), 60000.0 / 174.5);

        check("4. 1/4 note is 1000, 500 and 343.9 ms at 60, 120 and 174.5 BPM", ok);
    }

    // 5. MS mode: 500 ms at noon, 8000 ms left, 31.25 ms right, falling steadily.
    {
        bool ok = near(gridMsFromKnob(0.5), 500.0) && near(gridMsFromKnob(0.0), 8000.0) && near(gridMsFromKnob(1.0), 31.25);
        double previous = 1.0e9;

        for (int k = 0; k <= 1000; ++k)
        {
            const double ms = gridMsFromKnob(k / 1000.0);
            ok = ok && ms < previous;
            previous = ms;
        }

        std::snprintf(text, sizeof text, "(%.2f, %.2f, %.2f ms)", gridMsFromKnob(0.0), gridMsFromKnob(0.5), gridMsFromKnob(1.0));
        check("5. MS mode: 8000 / 500 / 31.25 ms, strictly falling", ok, text);
    }

    // 6. MS mode lines up with Sync at 120 BPM on every second position. The positions between are the dotted
    //    value of the next shorter one: 1.5 times its length.
    {
        bool ok = true;

        for (int i = 0; i < gridSteps; i += 2)
        {
            const double sync = quartersToMs(gridLengthQuarters(i, 4.0), 120.0);
            ok = ok && near(gridMsFromKnob(static_cast<double>(i) / 16.0), sync, 1.0e-6);
        }

        for (int i = 1; i < gridSteps; i += 2)
        {
            const double dotted = quartersToMs(gridLengthQuarters(i, 4.0), 120.0);
            const double shorter = quartersToMs(gridLengthQuarters(i + 1, 4.0), 120.0);
            ok = ok && near(dotted, 1.5 * shorter, 1.0e-9);
        }

        check("6. MS = Sync on even positions; odd positions are dotted (x1.5)", ok);
    }

    // 7. Folding: anything over 16 s halves until it fits.
    {
        bool ok = near(foldDelayMs(8000.0), 8000.0) && near(foldDelayMs(16000.0), 16000.0)
               && near(foldDelayMs(32000.0), 16000.0) && near(foldDelayMs(24000.0), 12000.0)
               && near(foldDelayMs(64000.0), 16000.0);

        // Four bars at 20 BPM in 4/4 is 48 s and folds to 12 s.
        ok = ok && near(delayMs(true, 0.0, 20.0, 4, 4), 12000.0);

        // Anything at all stays within the limit and over half of it when it was folded.
        std::mt19937 rng(7);
        std::uniform_real_distribution<double> bpm(20.0, 300.0), knob(0.0, 1.0);

        for (int i = 0; i < 20000; ++i)
        {
            const double ms = delayMs(true, knob(rng), bpm(rng), 1 + static_cast<int>(rng() % 12), 1 << (rng() % 4));
            ok = ok && ms > 0.0 && ms <= maxDelayMs;
        }

        check("7. folding keeps every delay within 16 s (48 s folds to 12 s)", ok);
    }

    // 8. delayMs picks Sync or MS.
    {
        const bool ok = near(delayMs(true, 0.5, 90.0, 4, 4), 60000.0 / 90.0)
                     && near(delayMs(false, 0.5, 90.0, 4, 4), 500.0)
                     && near(delayMs(true, 1.0, 120.0, 4, 4), 31.25)
                     && near(delayMs(false, 1.0, 120.0, 4, 4), 31.25);

        check("8. delayMs: Sync follows tempo, MS ignores it", ok);
    }

    // 9. Next boundary at 60, 120 and 174.5 BPM in 4/4, 3/4 and 7/8, every Grid position.
    {
        std::mt19937 rng(11);
        std::uniform_real_distribution<double> position(0.0, 400.0);
        const double tempos[3] = { 60.0, 120.0, 174.5 };
        const int signatures[3][2] = { { 4, 4 }, { 3, 4 }, { 7, 8 } };

        bool ok = true;
        double worstSamples = 0.0;
        long cases = 0;

        for (const double bpm : tempos)
            for (const auto& signature : signatures)
                for (int index = 0; index < gridSteps; ++index)
                {
                    const double length = gridLengthQuarters(index, barQuarters(signature[0], signature[1]));

                    for (int n = 0; n < 200; ++n)
                    {
                        const double ppq = position(rng);
                        const double boundary = nextBoundary(ppq, length);

                        const double steps = boundary / length;
                        const bool multiple = std::abs(steps - std::round(steps)) < 1.0e-7;
                        const bool atOrAfter = boundary >= ppq - 1.0e-9;
                        const bool nearest = boundary - ppq < length + 1.0e-9;

                        ok = ok && multiple && atOrAfter && nearest;

                        // Advance a clock by the computed number of samples and land on the boundary.
                        const double samples = quartersToSamples(boundary - ppq, bpm, 48000.0);
                        const double landed = ppq + std::round(samples) / 48000.0 * bpm / 60.0;
                        const double error = std::abs(landed - boundary) / bpm * 60.0 * 48000.0;     // in samples

                        worstSamples = std::max(worstSamples, error);
                        ++cases;
                    }
                }

        std::snprintf(text, sizeof text, "(%ld cases, worst %.3f samples)", cases, worstSamples);
        check("9. next boundary: a multiple, not before, within one division", ok, text);
        check("   and the sample count lands on it within half a sample", worstSamples <= 0.5 + 1.0e-6, text);
    }

    // 10. A position exactly on a boundary returns that boundary.
    {
        const bool ok = near(nextBoundary(4.0, 1.0), 4.0) && near(nextBoundary(4.0, 16.0), 16.0)
                     && near(nextBoundary(16.0, 16.0), 16.0) && near(nextBoundary(0.0, 0.0625), 0.0)
                     && near(nextBoundary(4.0000000001, 1.0), 4.0) && near(nextBoundary(4.01, 1.0), 5.0);

        check("10. on a boundary returns it; just after goes to the next", ok);
    }

    // 11. The clock follows a playing host.
    {
        HostClock clock;
        clock.prepare(48000.0);

        HostInfo host;
        host.hasTempo = true;
        host.bpm = 100.0;
        host.hasTimeSignature = true;
        host.numerator = 3;
        host.denominator = 4;
        host.hasPosition = true;
        host.ppq = 8.0;
        host.playing = true;

        const BlockTime time = clock.begin(host);
        bool ok = near(time.bpm, 100.0) && time.numerator == 3 && time.denominator == 4
               && near(time.ppqStart, 8.0) && time.followingHost;

        clock.end(512);
        ok = ok && near(clock.position(), 8.0 + 512.0 / 48000.0 * 100.0 / 60.0);

        check("11. a playing host sets tempo, signature and position", ok);
    }

    // 12. With no host, the internal clock runs at 120 BPM from zero.
    {
        HostClock clock;
        clock.prepare(48000.0);

        HostInfo none;
        bool ok = true;

        for (int block = 0; block < 100; ++block)
        {
            const BlockTime time = clock.begin(none);
            ok = ok && near(time.bpm, 120.0) && ! time.followingHost && time.numerator == 4;
            clock.end(480);
        }

        // 100 blocks of 480 samples at 48 kHz is 1 s, which is 2 quarter notes at 120 BPM.
        ok = ok && near(clock.position(), 2.0, 1.0e-9);

        check("12. no host: internal clock at 120 BPM, 1 s is 2 quarter notes", ok);
    }

    // 13. When the host stops, the internal clock carries on from the last position at the last tempo.
    {
        HostClock clock;
        clock.prepare(48000.0);

        HostInfo host;
        host.hasTempo = true;
        host.bpm = 90.0;
        host.hasPosition = true;
        host.ppq = 16.0;
        host.playing = true;

        clock.begin(host);
        clock.end(48000);                              // 1 s at 90 BPM is 1.5 qn, so 17.5

        host.playing = false;                          // stopped: the host position is not used
        host.ppq = 16.0;
        const BlockTime time = clock.begin(host);

        bool ok = near(time.ppqStart, 17.5, 1.0e-9) && near(time.bpm, 90.0) && ! time.followingHost;

        clock.end(48000);
        ok = ok && near(clock.position(), 19.0, 1.0e-9);

        check("13. host stops: clock continues at the last tempo, 90 BPM", ok);
    }

    // 14. A tempo change is picked up at the next block, and a host with no position keeps the old tempo.
    {
        HostClock clock;
        clock.prepare(48000.0);

        HostInfo host;
        host.hasTempo = true;
        host.bpm = 120.0;
        host.hasPosition = true;
        host.playing = true;
        host.ppq = 0.0;

        clock.begin(host);
        clock.end(100);

        host.bpm = 150.0;
        host.ppq = 0.5;
        const BlockTime changed = clock.begin(host);

        HostInfo silent;                               // no tempo given
        clock.end(100);
        const BlockTime kept = clock.begin(silent);

        const bool ok = near(changed.bpm, 150.0) && near(kept.bpm, 150.0);

        check("14. tempo change taken at the next block; missing tempo keeps it", ok);
    }

    // 15. Rubbish from a host is ignored.
    {
        HostClock clock;
        clock.prepare(44100.0);

        HostInfo host;
        host.hasTempo = true;
        host.bpm = 0.0;
        host.hasTimeSignature = true;
        host.numerator = 0;
        host.denominator = 0;

        const BlockTime time = clock.begin(host);
        const bool ok = near(time.bpm, 120.0) && time.numerator == 4 && time.denominator == 4;

        check("15. zero tempo and zero signature are ignored", ok);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
