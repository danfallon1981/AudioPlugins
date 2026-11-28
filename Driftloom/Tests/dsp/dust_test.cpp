#include "../../Source/Dust.h"
#include <algorithm>
#include <complex>
#include <cstdio>
#include <vector>

using namespace driftloom;

// The knob position that gives a chosen effect travel (see Travel.h). Old tests described
// behaviour at an effect travel; they now run at the knob that produces it.
static double knobFor(double effect)
{
    double lo = 0.0, hi = 1.0;

    for (int i = 0; i < 60; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        (driftloom::effectTravel(mid) < effect ? lo : hi) = mid;
    }

    return 0.5 * (lo + hi);
}

static int fails = 0;
static const double pi = 3.14159265358979323846;
static const double fs = 48000.0;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

static double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

struct Run
{
    std::vector<float> dustL, dustR;   // output minus input
};

// Runs a signal through the engine and returns what Dust added.
template <typename In>
static Run run(double knob, double seconds, In input, std::uint64_t seed = 5, bool hiss = true)
{
    DustEngine e;
    e.prepare(fs, seed);
    e.setHissEnabled(hiss);
    e.setKnob(knob);
    e.reset(seed);

    Run r;
    const long n = static_cast<long>(seconds * fs);
    r.dustL.reserve(static_cast<size_t>(n));
    r.dustR.reserve(static_cast<size_t>(n));

    for (long i = 0; i < n; ++i)
    {
        const float x = input(i);
        float l = x, rr = x;
        e.processStereo(l, rr);
        r.dustL.push_back(l - x);
        r.dustR.push_back(rr - x);
    }

    return r;
}

// A quiet tone that keeps the gate open.
static float tone(long n) { return 0.05f * static_cast<float>(std::sin(2.0 * pi * 1000.0 * static_cast<double>(n) / fs)); }

static double rmsOf(const std::vector<float>& x, long from, long to)
{
    double s = 0;

    for (long i = from; i < to; ++i)
        s += static_cast<double>(x[static_cast<size_t>(i)]) * x[static_cast<size_t>(i)];

    return std::sqrt(s / static_cast<double>(to - from));
}

static void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();

    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;

        for (; j & bit; bit >>= 1)
            j ^= bit;

        j ^= bit;

        if (i < j)
            std::swap(a[i], a[j]);
    }

    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double angle = -2.0 * pi / static_cast<double>(len);
        const std::complex<double> wl(std::cos(angle), std::sin(angle));

        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1.0, 0.0);

            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = a[i + j];
                const auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// Average power per bin between two frequencies, Welch averaged.
static double bandPower(const std::vector<float>& x, double lowHz, double highHz)
{
    const size_t segment = 4096;
    std::vector<double> psd(segment / 2, 0.0);
    int count = 0;

    for (size_t start = 0; start + segment <= x.size() && count < 400; start += segment)
    {
        std::vector<std::complex<double>> a(segment);

        for (size_t i = 0; i < segment; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(i) / static_cast<double>(segment));
            a[i] = static_cast<double>(x[start + i]) * w;
        }

        fft(a);

        for (size_t k = 0; k < segment / 2; ++k)
            psd[k] += std::norm(a[k]);

        ++count;
    }

    double sum = 0;
    int bins = 0;

    for (size_t k = 0; k < segment / 2; ++k)
    {
        const double hz = static_cast<double>(k) * fs / static_cast<double>(segment);

        if (hz >= lowHz && hz < highHz)
        {
            sum += psd[k];
            ++bins;
        }
    }

    return sum / bins / count;
}

// Groups of samples above a threshold, separated by at least `gap` samples.
static std::vector<long> findEvents(const std::vector<double>& x, double threshold, long gap)
{
    std::vector<long> events;
    long last = -gap - 1;

    for (long i = 0; i < static_cast<long>(x.size()); ++i)
    {
        if (std::abs(x[static_cast<size_t>(i)]) > threshold)
        {
            if (i - last > gap)
                events.push_back(i);

            last = i;
        }
    }

    return events;
}

//==============================================================================
int main()
{
    char text[700];

    // 1. Mapping.
    {
        const auto n = dustMapping(-0.8), c = dustMapping(0.0), p = dustMapping(0.8), at20 = dustMapping(knobFor(0.2)), at60 = dustMapping(knobFor(0.6));   // 80% of turn is the original far end
        const auto near = [](double a, double b) { return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b)); };
        const bool anchors = near(c.hissDb, -72.0) && std::abs(p.hissDb + 56.0) < 0.01 && near(n.hissDb, -84.0)
                          && near(c.tickRate, 0.2) && near(n.tickRate, 8.0) && near(p.tickRate, 1.5)
                          && near(c.tickPeakDb, -60.0) && near(n.tickPeakDb, -40.0) && near(p.tickPeakDb, -48.0)
                          && near(n.popRate, 0.4) && near(c.popRate, 0.0) && near(n.popPeakDb, -38.0)
                          && near(c.openness, 0.0) && near(dustMapping(-0.95).openness, 1.0) && near(dustMapping(0.95).openness, 1.0)
                          && near(dustMapping(0.5).openness, 0.0) && near(dustMapping(0.95).openness, 1.0);

        double worst = 0, worstAbs = 0;

        for (double k = -1.0; k < 1.0; k += 0.001)
        {
            const auto a = dustMapping(k), b = dustMapping(k + 0.001);
            worst = std::max({ worst, std::abs(std::pow(10.0, (b.hissDb - a.hissDb) / 20.0) - 1.0),
                               std::abs(b.tickRate / a.tickRate - 1.0), std::abs(b.tickPeakDb - a.tickPeakDb) / 20.0 });
            worstAbs = std::max({ worstAbs, std::abs(b.popRate - a.popRate), std::abs(b.openness - a.openness) });
        }

        std::snprintf(text, sizeof text,
            "1. Mapping anchors exact %d. Hiss at effect travel 0.2 and 0.6 %.1f and %.1f dB (want -63.6 and -58.1: unchanged at 0.2, softened by 2.3 dB at 0.6). At 80%% of turn %.1f dB (was -50, now -56) and at the end %.1f dB (was -46.9, now -53.9). Largest change per 0.001 of knob %.2f%% (want under 6%%: the hiss curve is steepest at 12 o'clock, about 0.45 dB for the first 0.1%% of knob travel), pops and gate %.4f (want under 0.02)",
            anchors, at20.hissDb, at60.hissDb, p.hissDb, dustMapping(1.0).hissDb, worst * 100.0, worstAbs);
        report(text, anchors && std::abs(at20.hissDb + 63.6) < 0.2 && std::abs(at60.hissDb + 58.1) < 0.2
                     && std::abs(dustMapping(1.0).hissDb + 53.9) < 0.1 && worst < 0.06 && worstAbs < 0.02);
    }

    // 2. Hiss level, with the gate held open by a tone.
    std::vector<float> hissAt60;
    {
        const struct { double knob; double want; } rows[] = { { 0.0, -72.0 }, { knobFor(0.2), -63.6 }, { knobFor(0.6), -58.1 }, { 0.8, -56.0 }, { 1.0, dustMapping(1.0).hissDb } };

        for (const auto& row : rows)
        {
            const auto r = run(row.knob, 120.0, tone);
            const double level = db(rmsOf(r.dustL, 0, static_cast<long>(120 * fs)));

            if (row.knob == knobFor(0.6))
                hissAt60 = r.dustL;

            std::snprintf(text, sizeof text,
                "2. Dust level at knob %+.2f: %.2f dBFS RMS (want %.1f within 1.0)", row.knob, level, row.want);
            report(text, std::abs(level - row.want) < 1.0);
        }
    }

    // 3. Hiss colour: peaks in the middle of the spectrum.
    {
        const double low = bandPower(hissAt60, 100, 500), mid = bandPower(hissAt60, 2000, 6000), high = bandPower(hissAt60, 12000, 20000);
        std::snprintf(text, sizeof text,
            "3. Hiss spectrum: 2 to 6 kHz is %.1f dB above 100 to 500 Hz and %.1f dB above 12 to 20 kHz (want both above 3 dB)",
            10.0 * std::log10(mid / low), 10.0 * std::log10(mid / high));
        report(text, mid > 2.0 * low && mid > 2.0 * high);
    }

    // 4 and 5. Crackle at 7 o'clock: ticks and pops.
    {
        const double seconds = 240.0;
        const auto r = run(-1.0, seconds, tone, 5, false);   // hiss muted: ticks and pops alone, at the end of the headroom
        const auto want = dustMapping(-1.0);

        // Ticks: second difference, which low pops hardly show.
        std::vector<double> d2(r.dustL.size(), 0.0);

        for (size_t i = 1; i + 1 < r.dustL.size(); ++i)
            d2[i] = static_cast<double>(r.dustL[i + 1]) - 2.0 * r.dustL[i] + r.dustL[i - 1];

        // Both channels carry the same events, so find them on the louder of the two.
        std::vector<double> d2r(r.dustR.size(), 0.0);

        for (size_t i = 1; i + 1 < r.dustR.size(); ++i)
            d2r[i] = static_cast<double>(r.dustR[i + 1]) - 2.0 * r.dustR[i] + r.dustR[i - 1];

        std::vector<double> both(d2.size());

        for (size_t i = 0; i < d2.size(); ++i)
            both[i] = std::max(std::abs(d2[i]), std::abs(d2r[i]));

        const auto events = findEvents(both, 8.0e-5, static_cast<long>(0.008 * fs));
        std::vector<double> peaksDb;
        double shareSum = 0;
        int shareCount = 0;

        for (long e : events)
        {
            double peak = 0, e4 = 0, e12 = 0;

            for (long i = e - 10; i < e + static_cast<long>(0.012 * fs) && i + 1 < static_cast<long>(r.dustL.size()); ++i)
            {
                const double v = std::max(std::abs(static_cast<double>(r.dustL[static_cast<size_t>(i)])), std::abs(static_cast<double>(r.dustR[static_cast<size_t>(i)])));
                const double sq = static_cast<double>(r.dustL[static_cast<size_t>(i)]) * r.dustL[static_cast<size_t>(i)]
                                + static_cast<double>(r.dustR[static_cast<size_t>(i)]) * r.dustR[static_cast<size_t>(i)];

                if (i < e + static_cast<long>(0.003 * fs))
                    peak = std::max(peak, v);

                if (i < e + static_cast<long>(0.004 * fs))
                    e4 += sq;

                e12 += sq;
            }

            peaksDb.push_back(db(peak));
            shareSum += e4 / e12;
            ++shareCount;
        }

        std::sort(peaksDb.begin(), peaksDb.end());
        const double rate = static_cast<double>(events.size()) / seconds;
        const double median = peaksDb[peaksDb.size() / 2], loudest = peaksDb.back();

        std::snprintf(text, sizeof text,
            "4. Ticks at knob -100%% (headroom): %.2f per second (want %.2f within 12%%), typical peak %.1f dBFS (want %.1f within 3), loudest %.1f dBFS (want under -22: a loud pop can add to a tick), %.0f%% of a tick's sound lands in 4 ms (want over 90%%)",
            rate, want.tickRate, median, want.tickPeakDb, loudest, 100.0 * shareSum / shareCount);
        report(text, std::abs(rate / want.tickRate - 1.0) < 0.12 && std::abs(median - want.tickPeakDb) < 3.0 && loudest < -22.0 && shareSum / shareCount > 0.90);

        // Pops: low-pass at 300 Hz twice, which ticks hardly show.
        const auto popRate = [&](const Run& run, double seconds2)
        {
            std::vector<double> lp(run.dustL.size(), 0.0);
            double a = 0, b = 0;
            const double coef = 1.0 - std::exp(-2.0 * pi * 300.0 / fs);

            for (size_t i = 0; i < lp.size(); ++i)
            {
                a += coef * (static_cast<double>(run.dustL[i]) - a);
                b += coef * (a - b);
                lp[i] = b;
            }

            return static_cast<double>(findEvents(lp, 0.0025, static_cast<long>(0.060 * fs)).size()) / seconds2;
        };

        const double atSeven = popRate(r, seconds);
        const double atTwelve = popRate(run(0.0, 120.0, tone, 5, false), 120.0);
        const double atFive = popRate(run(1.0, 120.0, tone, 5, false), 120.0);

        std::snprintf(text, sizeof text,
            "5. Pops per second: %.2f at knob -100%% (the mean is %.2f and quiet ones fall under the detection threshold, want 0.6 to 1.05 of it), %.2f at 0%% and %.2f at +100%% (want 0)",
            atSeven, want.popRate, atTwelve, atFive);
        report(text, atSeven > 0.6 * want.popRate && atSeven < 1.05 * want.popRate && atTwelve == 0.0 && atFive == 0.0);
    }

    // 6. Silence stays silent. The gate follows the signal.
    {
        // Never any signal: exactly nothing, at 12 o'clock.
        const auto none = run(0.0, 20.0, [](long) { return 0.0f; });
        bool silent = true;

        for (size_t i = 0; i < none.dustL.size(); ++i)
            silent = silent && none.dustL[i] == 0.0f && none.dustR[i] == 0.0f;

        // One second of tone, then silence.
        const auto burst = run(0.0, 12.0, [](long n) { return n < static_cast<long>(fs) ? tone(n) : 0.0f; });
        const double during = db(rmsOf(burst.dustL, static_cast<long>(0.5 * fs), static_cast<long>(fs)));
        const double tail = db(rmsOf(burst.dustL, static_cast<long>(1.5 * fs), static_cast<long>(3.5 * fs)));

        bool after = true;

        for (long i = static_cast<long>(4.6 * fs); i < static_cast<long>(12 * fs); ++i)
            after = after && burst.dustL[static_cast<size_t>(i)] == 0.0f;

        // Partway open with no signal: smoothstep gain.
        const auto open = run(0.8, 60.0, tone);
        const auto part = run(0.8, 60.0, [](long) { return 0.0f; });
        const double ratio = db(rmsOf(part.dustL, static_cast<long>(5 * fs), static_cast<long>(60 * fs)) / rmsOf(open.dustL, static_cast<long>(5 * fs), static_cast<long>(60 * fs)));
        const double want = db(dustSmoothstep(dustOpenStart, dustOpenEnd, 0.8));

        // Fully open near either end, with no signal at all.
        const auto nearFive = run(0.97, 60.0, [](long) { return 0.0f; });
        const auto nearFiveOn = run(0.97, 60.0, tone);
        const auto nearSeven = run(-0.97, 60.0, [](long) { return 0.0f; });

        const double five = db(rmsOf(nearFive.dustL, static_cast<long>(5 * fs), static_cast<long>(60 * fs)) / rmsOf(nearFiveOn.dustL, static_cast<long>(5 * fs), static_cast<long>(60 * fs)));
        const double seven = db(rmsOf(nearSeven.dustL, static_cast<long>(5 * fs), static_cast<long>(60 * fs)));

        std::snprintf(text, sizeof text,
            "6. Gate. 12 o'clock, no signal ever: exactly silent %d. After 1 s of signal: %.1f dBFS while it plays, %.1f dBFS in the 3 s after (want about -72 both), exactly silent from 3.6 s later %d. At 0.8 of travel with no signal: %.2f dB against open (want %.2f within 0.6). At 0.97 of travel with no signal: %.2f dB against open (want within 0.3) at 5 o'clock, %.1f dBFS at 7 o'clock (want above -80)",
            silent, during, tail, after, ratio, want, five, seven);
        report(text, silent && std::abs(during + 72.0) < 1.5 && std::abs(tail + 72.0) < 1.5 && after
                     && std::abs(ratio - want) < 0.6 && std::abs(five) < 0.3 && seven > -80.0);
    }

    // 7. Dust does not depend on the signal's level.
    {
        const auto a = run(0.6, 20.0, tone);
        const auto b = run(0.6, 20.0, [](long n) { return 10.0f * tone(n); });
        double worstDiff = 0;

        for (size_t i = 0; i < a.dustL.size(); ++i)
            worstDiff = std::max({ worstDiff, static_cast<double>(std::abs(a.dustL[i] - b.dustL[i])), static_cast<double>(std::abs(a.dustR[i] - b.dustR[i])) });

        std::snprintf(text, sizeof text,
            "7. The same dust under a quiet and a loud signal: largest difference %.1e (want under 1e-6, which is float rounding of the sum)", worstDiff);
        report(text, worstDiff < 1.0e-6);
    }

    // 8. Repeatability.
    {
        const auto a = run(0.6, 10.0, tone, 7), b = run(0.6, 10.0, tone, 7), c = run(0.6, 10.0, tone, 8);
        report("8. Same seed repeats exactly, a different seed gives different dust", a.dustL == b.dustL && a.dustL != c.dustL);
    }

    // 9. Peak bound at every setting.
    {
        double worst = 0;

        for (double knob : { -1.0, -0.6, 0.0, 0.6, 1.0 })
        {
            const auto r = run(knob, 120.0, tone);

            for (size_t i = 0; i < r.dustL.size(); ++i)
                worst = std::max({ worst, static_cast<double>(std::abs(r.dustL[i])), static_cast<double>(std::abs(r.dustR[i])) });
        }

        std::snprintf(text, sizeof text,
            "9. Largest dust sample across five settings, 120 s each: %.4f, %.1f dBFS (want under 0.08, -22 dBFS)", worst, db(worst));
        report(text, worst < 0.08);
    }

    // 10. Hiss is independent left and right.
    {
        const auto r = run(0.8, 60.0, tone);
        double ll = 0, rr = 0, lr = 0;

        for (size_t i = 0; i < r.dustL.size(); ++i)
        {
            ll += static_cast<double>(r.dustL[i]) * r.dustL[i];
            rr += static_cast<double>(r.dustR[i]) * r.dustR[i];
            lr += static_cast<double>(r.dustL[i]) * r.dustR[i];
        }

        const double rho = lr / std::sqrt(ll * rr);
        std::snprintf(text, sizeof text, "10. Left and right correlation of the hiss at 0.8 of travel: %.3f (want under 0.05)", rho);
        report(text, std::abs(rho) < 0.05);
    }

    // 11. The hiss level wanders slowly. One-second levels at 0.6 of travel.
    {
        const auto r = run(0.6, 600.0, tone);
        std::vector<double> levels;

        for (long s = 5; s < 600; ++s)
            levels.push_back(db(rmsOf(r.dustL, static_cast<long>(s * fs), static_cast<long>((s + 1) * fs))));

        double mean = 0, sq = 0;

        for (double v : levels)
            mean += v;

        mean /= static_cast<double>(levels.size());

        for (double v : levels)
            sq += (v - mean) * (v - mean);

        const double sd = std::sqrt(sq / static_cast<double>(levels.size()));
        std::snprintf(text, sizeof text,
            "11. One-second hiss levels over 600 s: mean %.1f dBFS, spread %.2f dB (want 0.6 to 1.8: a slow wander, not a steady level)", mean, sd);
        report(text, sd > 0.6 && sd < 1.8);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
