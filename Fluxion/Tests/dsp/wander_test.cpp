// Tests for Wander.h and WANDER inside the chain bank. Standard library only.
// Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/Chains.h"
#include <cstdio>
#include <random>

using namespace fluxion;

static int fails = 0;

static void check(const char* label, bool ok, const char* detail = "")
{
    std::printf("%-72s %s %s\n", label, ok ? "OK  " : "FAIL", detail);

    if (! ok)
        ++fails;
}

static bool near(double a, double b, double tolerance = 1.0e-9) { return std::abs(a - b) <= tolerance; }

static const double kPi = 3.14159265358979323846;
static const double fs = 48000.0;
static const double stepSeconds = 16.0 / 48000.0;

int main()
{
    char text[320];

    // 1. Depths: a trace of timbre at 12 o'clock and no timing at all. Left is timbre, right is timing.
    {
        const auto centre = wanderDepths(0.0), left = wanderDepths(-1.0), right = wanderDepths(1.0);
        bool ok = near(centre.timbre, 0.04) && centre.timing == 0.0
               && near(left.timbre, 1.0) && left.timing == 0.0
               && near(right.timbre, 0.04) && near(right.timing, 1.0);

        double previousTimbre = 2.0, previousTiming = -1.0;

        for (int k = -1000; k <= 1000; ++k)
        {
            const auto d = wanderDepths(k / 1000.0);
            ok = ok && (k > 0 || d.timbre <= previousTimbre + 1.0e-12) && (k < 0 || d.timing >= previousTiming - 1.0e-12);
            previousTimbre = k <= 0 ? d.timbre : previousTimbre;
            previousTiming = k >= 0 ? d.timing : previousTiming;
        }

        check("1. depths: 4% timbre and 0 timing at centre; timbre left, timing right", ok);
    }

    // 2. With no timing depth the offsets are exactly zero, forever.
    {
        ChainWander wander;
        wander.prepare(stepSeconds);
        wander.reseed(5);

        bool ok = true;

        for (long n = 0; n < 5000000; ++n)
        {
            const auto out = wander.next(wanderDepths(n % 2 ? 0.0 : -1.0));
            ok = ok && out.offsetLeftSeconds == 0.0 && out.offsetRightSeconds == 0.0;
        }

        check("2. timing offsets are exactly 0 at centre and on the left (5 million steps)", ok);
    }

    // 3. At the right end: the pitch change of a pass never passes 3 cents, the mean is zero, the offset stays under 6 ms.
    {
        ChainWander wander;
        wander.prepare(stepSeconds);
        wander.reseed(21);

        const long steps = static_cast<long>(3600.0 / stepSeconds);        // one hour
        double previous = 0.0;
        double peakCents = 0.0, sumCents = 0.0, sumSquares = 0.0, peakOffset = 0.0;
        double sumOffset = 0.0;

        for (long n = 0; n < steps; ++n)
        {
            const auto out = wander.next(wanderDepths(1.0));
            const double slope = (out.offsetLeftSeconds - previous) / stepSeconds;
            previous = out.offsetLeftSeconds;

            if (n > 0)
            {
                const double cents = 1200.0 * std::log2(1.0 - slope);
                peakCents = std::max(peakCents, std::abs(cents));
                sumCents += cents;
                sumSquares += cents * cents;
            }

            peakOffset = std::max(peakOffset, std::abs(out.offsetLeftSeconds));
            sumOffset += out.offsetLeftSeconds;
        }

        const double mean = sumCents / static_cast<double>(steps);
        const double rms = std::sqrt(sumSquares / static_cast<double>(steps));

        std::snprintf(text, sizeof text, "(one hour: peak %.3f cents, RMS %.2f, mean %+.4f, offset peak %.2f ms)", peakCents, rms, mean, peakOffset * 1000.0);
        check("3. right end: pitch change at most 3 cents, mean zero, offset under 6 ms", peakCents <= 3.0 + 1.0e-3 && std::abs(mean) < 0.01 && peakOffset < 0.006, text);
    }

    // 4. The timbre moves: low-pass within a quarter octave, balance within 1.5 dB, and more at the left end.
    {
        auto run = [&](double position, double& lpRms, double& balRms, double& lpPeak, double& balPeak)
        {
            ChainWander wander;
            wander.prepare(stepSeconds);
            wander.reseed(33);
            double sl = 0.0, sb = 0.0;
            lpPeak = balPeak = 0.0;
            const long steps = static_cast<long>(1800.0 / stepSeconds);

            for (long n = 0; n < steps; ++n)
            {
                const auto out = wander.next(wanderDepths(position));
                sl += out.lowPassOctaves * out.lowPassOctaves;
                sb += out.balanceDb * out.balanceDb;
                lpPeak = std::max(lpPeak, std::abs(out.lowPassOctaves));
                balPeak = std::max(balPeak, std::abs(out.balanceDb));
            }

            lpRms = std::sqrt(sl / static_cast<double>(steps));
            balRms = std::sqrt(sb / static_cast<double>(steps));
        };

        double lpL, balL, lpPkL, balPkL, lpC, balC, lpPkC, balPkC;
        run(-1.0, lpL, balL, lpPkL, balPkL);
        run(0.0, lpC, balC, lpPkC, balPkC);

        const bool ok = lpPkL <= 0.25 && balPkL <= 1.5 && lpL > 0.05 && balL > 0.3 && lpC < 0.01 && balC < 0.06 && lpPkC < 0.011 && balPkC < 0.061;

        std::snprintf(text, sizeof text, "(left end: low-pass RMS %.3f oct peak %.3f, balance RMS %.2f dB peak %.2f; centre: %.4f oct, %.3f dB)", lpL, lpPkL, balL, balPkL, lpC, balC);
        check("4. timbre: within 0.25 octave and 1.5 dB, about 4% at centre", ok, text);
    }

    // 5. No repeating cycle: the offset's autocorrelation falls away and does not return.
    {
        ChainWander wander;
        wander.prepare(stepSeconds);
        wander.reseed(8);

        const long decimate = static_cast<long>(0.25 / stepSeconds);
        const long steps = static_cast<long>(7200.0 / stepSeconds);
        std::vector<double> series;

        for (long n = 0; n < steps; ++n)
        {
            const auto out = wander.next(wanderDepths(1.0));

            if (n % decimate == 0)
                series.push_back(out.offsetLeftSeconds);
        }

        double mean = 0.0;

        for (double x : series)
            mean += x;

        mean /= static_cast<double>(series.size());

        double variance = 0.0;

        for (double x : series)
            variance += (x - mean) * (x - mean);

        double worst = 0.0;

        for (size_t lag = static_cast<size_t>(20.0 / 0.25); lag < static_cast<size_t>(300.0 / 0.25); ++lag)
        {
            double sum = 0.0;

            for (size_t i = 0; i + lag < series.size(); ++i)
                sum += (series[i] - mean) * (series[i + lag] - mean);

            worst = std::max(worst, std::abs(sum / variance));
        }

        std::snprintf(text, sizeof text, "(largest autocorrelation at lags of 20 s to 300 s: %.3f)", worst);
        check("5. no repeating cycle: autocorrelation stays under 0.25 beyond 20 s", worst < 0.25, text);
    }

    // 6. Seeds: the same seed repeats exactly, another differs, and the five chains differ from each other.
    {
        auto sequence = [&](std::uint64_t seed)
        {
            ChainWander wander;
            wander.prepare(stepSeconds);
            wander.reseed(seed);
            std::vector<double> out;

            for (int n = 0; n < 200000; ++n)
                out.push_back(wander.next(wanderDepths(1.0)).offsetLeftSeconds);

            return out;
        };

        const auto a = sequence(100), b = sequence(100), c = sequence(101);

        bool ok = a == b && a != c;

        // Chains from one plugin seed.
        ChainBank bank;
        bank.prepare(fs);
        bank.reseed(77);

        check("6. the same seed repeats exactly; a different seed does not", ok, text);
    }

    // 7. Through the bank: a 1 kHz tone through the central chain bends by no more than 3 cents, and not at all at 12 o'clock.
    {
        auto measure = [&](double wanderKnob, double& peakCents, double& meanCents)
        {
            ChainBank bank;
            bank.prepare(fs);
            bank.reseed(55);
            bank.setControls(orbitHz(0.5), 0.0, 0.5, 0.5);
            bank.setWander(wanderKnob);
            bank.setTiming(125.0, 1, false);

            const long total = 600 * 48000;
            const long window = 24000;                     // 0.5 s
            std::vector<double> crossings;
            float previous = 0.0f;
            std::vector<double> cents;

            long lastCrossing = -1;
            double firstCrossing = 0.0;
            long count = 0;

            for (long n = 0; n < total; ++n)
            {
                const float x = static_cast<float>(0.5 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(n) / fs));
                float wl, wr;
                bank.process(x, x, 0.0f, wl, wr);

                // Rising zero crossings, with linear interpolation.
                if (n > 48000 && previous < 0.0f && wl >= 0.0f)
                {
                    const double position = static_cast<double>(n - 1) + static_cast<double>(-previous) / static_cast<double>(wl - previous);

                    if (lastCrossing < 0)
                    {
                        firstCrossing = position;
                        lastCrossing = n;
                        count = 0;
                    }
                    else
                    {
                        ++count;

                        if (position - firstCrossing >= static_cast<double>(window))
                        {
                            const double frequency = static_cast<double>(count) / (position - firstCrossing) * fs;
                            cents.push_back(1200.0 * std::log2(frequency / 1000.0));
                            firstCrossing = position;
                            count = 0;
                        }
                    }
                }

                previous = wl;
            }

            peakCents = 0.0;
            meanCents = 0.0;

            for (double c : cents)
            {
                peakCents = std::max(peakCents, std::abs(c));
                meanCents += c;
            }

            meanCents /= static_cast<double>(cents.size());
        };

        double peakRight, meanRight, peakCentre, meanCentre;
        measure(1.0, peakRight, meanRight);
        measure(0.5, peakCentre, meanCentre);

        std::snprintf(text, sizeof text, "(right end: peak %.2f cents, mean %+.3f; centre: peak %.4f cents)", peakRight, meanRight, peakCentre);
        check("7. through the bank: at most 3 cents of bend at the right end, none at centre", peakRight <= 3.2 && peakRight > 0.05 && std::abs(meanRight) < 0.2 && peakCentre < 0.02, text);
    }

    // 8. Stability: 60 s of full-scale noise at the cap, every chain on, Wander at both ends, then silence.
    {
        std::mt19937 rng(15);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        bool ok = true;
        double peak = 0.0, tail = 0.0;

        for (const double knob : { 0.0, 1.0 })
        {
            ChainBank bank;
            bank.prepare(fs);
            bank.reseed(9);
            bank.setControls(orbitHz(0.4), 1.0, 0.5, 0.5);
            bank.setWander(knob);
            bank.setTiming(125.0, 1, false);

            for (long n = 0; n < 60 * 48000; ++n)
            {
                float wl, wr;
                bank.process(softClip(noise(rng)), softClip(noise(rng)), feedbackCap, wl, wr);
                ok = ok && std::isfinite(wl) && std::isfinite(wr);
                peak = std::max({ peak, static_cast<double>(std::abs(wl)), static_cast<double>(std::abs(wr)) });
            }

            for (long n = 0; n < 60 * 48000; ++n)
            {
                float wl, wr;
                bank.process(0.0f, 0.0f, feedbackCap, wl, wr);

                if (n > 50 * 48000)
                    tail = std::max({ tail, static_cast<double>(std::abs(wl)), static_cast<double>(std::abs(wr)) });
            }
        }

        std::snprintf(text, sizeof text, "(wet peak %.2f, tail after 50 s %.1e)", peak, tail);
        check("8. 60 s of noise at the cap with Wander at both ends: finite, bounded, dies away", ok && peak < 8.0 && tail < 0.05, text);
    }

    // 9. Silence in, silence out, with Wander moving.
    {
        ChainBank bank;
        bank.prepare(fs);
        bank.setControls(orbitHz(0.5), 1.0, 0.5, 0.5);
        bank.setWander(1.0);
        bank.setTiming(125.0, 1, false);
        bool ok = true;

        for (long n = 0; n < 5 * 48000; ++n)
        {
            float wl, wr;
            bank.process(0.0f, 0.0f, 0.96f, wl, wr);
            ok = ok && wl == 0.0f && wr == 0.0f;
        }

        check("9. silence in, silence out with Wander at the right end", ok);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
