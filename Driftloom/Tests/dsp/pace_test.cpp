#include "../../Source/Echo.h"
#include "../../Source/Pace.h"
#include "../../Source/Tremor.h"
#include "../../Source/Wander.h"
#include <algorithm>
#include <cstdio>
#include <vector>

using namespace driftloom;

static int fails = 0;
static const double fs = 48000.0;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

struct PitchStats
{
    double rms = 0, mean = 0, rise = 0, fall = 0, peakOffset = 0;
};

// Wander's pitch movement at a knob position and a Pace position, 600 s after 60 s of warm-up.
static PitchStats wanderStats(double wanderKnob, double paceKnob, std::uint64_t seed = 77)
{
    WanderMotion m;
    m.prepare(fs, seed);
    m.setKnob(wanderKnob);
    m.setPaceKnob(paceKnob);
    m.reset(seed);

    const double dt = m.stepDuration();
    const long warm = static_cast<long>(60.0 / dt), total = static_cast<long>(660.0 / dt);

    double sum = 0, sq = 0, riseSq = 0, fallSq = 0, last = 0, peak = 0;
    long riseCount = 0, fallCount = 0;

    for (long i = 0; i < total; ++i)
    {
        peak = std::max(peak, std::abs(m.step()));
        const double c = m.lastPitchCents();

        if (i > warm)
        {
            sum += c;
            sq += c * c;

            const double d = c - last;

            if (d > 0)
            {
                riseSq += d * d;
                ++riseCount;
            }
            else
            {
                fallSq += d * d;
                ++fallCount;
            }
        }

        last = c;
    }

    const double n = static_cast<double>(total - warm);
    PitchStats s;
    s.mean = sum / n;
    s.rms = std::sqrt(sq / n - s.mean * s.mean);
    s.rise = std::sqrt(riseSq / static_cast<double>(riseCount));
    s.fall = std::sqrt(fallSq / static_cast<double>(fallCount));
    s.peakOffset = peak;

    return s;
}

int main()
{
    char text[700];

    // 1. Mapping.
    {
        const auto n = paceMapping(-0.8), c = paceMapping(0.0), p = paceMapping(0.8);   // 80% of turn is the original far end
        const auto near = [](double a, double b) { return std::abs(a - b) <= 1e-9 * std::max(1e-3, std::abs(b)); };
        const bool anchors = near(n.attackSeconds, 0.400) && near(n.releaseSeconds, 0.150) && near(n.repeatStretch, 0.02)
                          && near(p.attackSeconds, 0.040) && near(p.releaseSeconds, 0.400) && near(p.repeatStretch, -0.02)
                          && ! c.active && near(c.repeatStretch, 0.0) && paceMapping(0.001).active == false && paceMapping(0.01).active;

        double worst = 0, biggest = 0;

        for (double k = -1.0; k < 1.0; k += 0.001)
        {
            const auto a = paceMapping(k), b = paceMapping(k + 0.001);
            worst = std::max({ worst, std::abs(b.attackSeconds / a.attackSeconds - 1.0), std::abs(b.releaseSeconds / a.releaseSeconds - 1.0) });
            biggest = std::max(biggest, std::abs(a.repeatStretch));
        }

        std::snprintf(text, sizeof text,
            "1. Mapping anchors exact %d, largest change per 0.001 of knob %.2f%% (want under 1%%), largest echo stretch %.4f per repeat (want at most 0.025, the end of the headroom)",
            anchors, worst * 100.0, biggest);
        report(text, anchors && worst < 0.01 && biggest <= 0.025 + 1e-12);
    }

    // 2. Pace does not change how much Wander moves: the pitch spread stays about the same.
    {
        bool ok = true;

        for (double wanderKnob : { 0.0, 1.0, -1.0 })
        {
            const auto base = wanderStats(wanderKnob, 0.0);
            const auto slow = wanderStats(wanderKnob, -1.0);
            const auto fast = wanderStats(wanderKnob, 1.0);
            std::snprintf(text, sizeof text,
                "2. Wander at %+.0f, pitch RMS in cents at Pace 12 o'clock %.2f, 7 o'clock %.2f, 5 o'clock %.2f (want each within 0.7 to 1.4 of 12 o'clock)",
                wanderKnob, base.rms, slow.rms, fast.rms);
            const bool good = slow.rms / base.rms > 0.7 && slow.rms / base.rms < 1.4 && fast.rms / base.rms > 0.7 && fast.rms / base.rms < 1.4;
            report(text, good);
            ok = ok && good;
        }
    }

    // 3. Pace changes the feel: movement rises slowly and falls quickly at 7 o'clock, the other way at 5.
    {
        const auto slow = wanderStats(0.0, -1.0), base = wanderStats(0.0, 0.0), fast = wanderStats(0.0, 1.0);
        const double a = slow.rise / slow.fall, b = base.rise / base.fall, c = fast.rise / fast.fall;
        std::snprintf(text, sizeof text,
            "3. Size of rising steps against falling steps in Wander's pitch: %.2f at Pace 7 o'clock (want under 0.8), %.2f at 12 (want 0.9 to 1.1), %.2f at 5 (want over 1.25)", a, b, c);
        report(text, a < 0.8 && b > 0.9 && b < 1.1 && c > 1.25);
    }

    // 4. Wander still cannot drift: mean pitch stays inside the delay cap's bound.
    {
        double worst = 0, offset = 0;

        for (double wanderKnob : { -1.0, 0.0, 1.0 })
        {
            for (double paceKnob : { -1.0, 1.0 })
            {
                const auto s = wanderStats(wanderKnob, paceKnob);
                worst = std::max(worst, std::abs(s.mean));
                offset = std::max(offset, s.peakOffset);
            }
        }

        std::snprintf(text, sizeof text,
            "4. Mean pitch over 600 s at Wander 7, 12, 5 o'clock with Pace at both ends: worst %.3f cents (hard bound 0.173, want under 0.2), largest delay offset %.1f ms (cap 30)",
            worst, offset * 1000.0);
        report(text, worst < 0.2 && offset < 0.030);
    }

    // 5. Tremor's movement keeps its size and its pitch guard with Pace at both ends.
    {
        const auto measure = [&](double paceKnob, double& levelRms, double& steepest, double& largest)
        {
            TremorMotion m;
            m.prepare(fs, 600);
            m.setKnob(1.0);
            m.setPaceKnob(paceKnob);
            m.reset(600);

            const double dt = m.stepDuration();
            double sq = 0, last = 0;
            long n = 0;
            steepest = 0;
            largest = 0;

            for (long i = 0; i < static_cast<long>(660.0 / dt); ++i)
            {
                const TremorFrame f = m.step(0.0);

                steepest = std::max({ steepest, std::abs(f.delayL - last) / dt });
                largest = std::max({ largest, std::abs(f.delayL), std::abs(f.delayR) });
                last = f.delayL;

                if (i > static_cast<long>(60.0 / dt))
                {
                    const double db = 10.0 * std::log10(f.gainL * f.gainR);
                    sq += db * db;
                    ++n;
                }
            }

            levelRms = std::sqrt(sq / static_cast<double>(n));
        };

        double base, slow, fast, s1, s2, s3, l1, l2, l3;
        measure(0.0, base, s1, l1);
        measure(-1.0, slow, s2, l2);
        measure(1.0, fast, s3, l3);

        std::snprintf(text, sizeof text,
            "5. Tremor at 5 o'clock, level movement RMS in dB at Pace 12, 7 and 5 o'clock: %.3f, %.3f, %.3f (want 7 and 5 within 0.7 to 1.4 of 12). Steepest delay slope %.4f%% (limit 0.0500%%), largest delay change %.0f microseconds (cap 450)",
            base, slow, fast, std::max({ s1, s2, s3 }) * 100.0, std::max({ l1, l2, l3 }) * 1e6);
        report(text, slow / base > 0.7 && slow / base < 1.4 && fast / base > 0.7 && fast / base < 1.4
                     && std::max({ s1, s2, s3 }) <= tremorMaxSlope * (1.0 + 1e-9) && std::max({ l1, l2, l3 }) <= 450e-6);
    }

    // 6. Echo spacing at 5 o'clock: repeats come at k x T + (k - 1) x stretch x T.
    {
        const double T = echoMapping(1.0).timeSeconds;
        bool ok = true;

        for (double paceKnob : { -1.0, 0.0, 1.0 })
        {
            EchoEngine e;
            e.prepare(fs);
            e.setKnob(1.0);
            e.setPaceKnob(paceKnob);
            e.reset();

            const long at = static_cast<long>(1.0 * fs);
            std::vector<float> out;

            for (long n = 0; n < static_cast<long>(6.0 * fs); ++n)
            {
                float l = n == at ? 0.2f : 0.0f, r = l;
                e.processStereo(l, r, 0.0);
                out.push_back(l);
            }

            const double stretch = paceMapping(paceKnob).repeatStretch;
            double position[5] {};

            for (int k = 1; k <= 4; ++k)
            {
                const double expected = at + (k * T + (k - 1) * stretch * T) * fs;
                double best = 0, bestAt = expected;

                // Smoothed magnitude, so the peak of a darkened repeat is found, not a ripple.
                for (long i = static_cast<long>(expected - 0.08 * fs); i < static_cast<long>(expected + 0.08 * fs); ++i)
                {
                    double v = 0;

                    for (long j = -12; j <= 12; ++j)
                        v += std::abs(out[static_cast<size_t>(i + j)]);

                    if (v > best)
                    {
                        best = v;
                        bestAt = static_cast<double>(i);
                    }
                }

                position[k] = (bestAt - static_cast<double>(at)) / fs;
            }

            double worst = 0;

            for (int k = 1; k <= 4; ++k)
                worst = std::max(worst, std::abs(position[k] - (k * T + (k - 1) * stretch * T)));

            std::snprintf(text, sizeof text,
                "6. Pace %+.0f (Echo at knob +100%%): repeats at %.3f, %.3f, %.3f, %.3f s (want %.3f, %.3f, %.3f, %.3f), worst error %.2f ms (want under 2). Spacing between repeats %.1f ms (%.0f ms at 0%%)",
                paceKnob, position[1], position[2], position[3], position[4],
                T, 2 * T + stretch * T, 3 * T + 2 * stretch * T, 4 * T + 3 * stretch * T, worst * 1000.0,
                (position[4] - position[2]) / 2.0 * 1000.0, T * 1000.0);
            const bool good = worst < 0.002;
            report(text, good);
            ok = ok && good;
        }
    }

    // 7. The spacing changes smoothly when Pace moves.
    {
        EchoEngine e;
        e.prepare(fs);
        e.setKnob(1.0);
        e.setPaceKnob(0.0);
        e.reset();
        e.setPaceKnob(1.0);

        double previous = e.currentStretch(), steepest = 0;

        for (long n = 0; n < static_cast<long>(10 * fs); ++n)
        {
            float l = 0, r = 0;
            e.processStereo(l, r, 0.0);
            steepest = std::max(steepest, std::abs(e.currentStretch() - previous) * fs * echoMapping(1.0).timeSeconds);
            previous = e.currentStretch();
        }

        std::snprintf(text, sizeof text,
            "7. Pace jump from 12 to 5 o'clock: repeat delay changes at most %.4f s per second (want under 0.05, so the pitch of the repeats slides under 5%%), arrives at %.4f (want -0.0250)",
            steepest, e.currentStretch());
        report(text, steepest < 0.05 && std::abs(e.currentStretch() + 0.025) < 0.0005);
    }

    // 8. 12 o'clock is untouched: no slew, and a tiny turn from centre does nothing either.
    {
        const auto run = [&](double paceKnob)
        {
            WanderMotion m;
            m.prepare(fs, 9);
            m.setKnob(0.7);
            m.setPaceKnob(paceKnob);
            m.reset(9);
            std::vector<double> out;

            for (int i = 0; i < 200000; ++i)
                out.push_back(m.step());

            return out;
        };

        const auto a = run(0.0), b = run(0.001), c = run(0.2);
        report("8. Wander is identical with Pace at 12 o'clock and with Pace 0.1% from it, and differs at 0.2", a == b && a != c);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
