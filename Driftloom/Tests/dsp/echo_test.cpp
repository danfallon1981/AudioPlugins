#include "../../Source/Echo.h"
#include "../../Source/Wander.h"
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

// Runs mono input through the engine (both channels the same). Wander offset is zero unless given.
template <typename In>
static std::vector<float> render(double knob, long samples, In input)
{
    EchoEngine e;
    e.prepare(fs);
    e.setKnob(knob);
    e.reset();

    std::vector<float> out;
    out.reserve(static_cast<size_t>(samples));

    for (long n = 0; n < samples; ++n)
    {
        float l = input(n), r = l;
        e.processStereo(l, r, 0.0);
        out.push_back(l);
    }

    return out;
}

static double rmsOf(const std::vector<float>& x, long from, long to)
{
    double s = 0;

    for (long i = from; i < to; ++i)
        s += static_cast<double>(x[static_cast<size_t>(i)]) * x[static_cast<size_t>(i)];

    return std::sqrt(s / static_cast<double>(to - from));
}

//==============================================================================
struct Demod
{
    Demod(double rate, double toneHz)
        : w0(2.0 * pi * toneHz / rate), coef(1.0 - std::exp(-2.0 * pi * 100.0 / rate)) {}

    void push(float x, long n)
    {
        std::complex<double> v = static_cast<double>(x) * std::polar(1.0, -w0 * static_cast<double>(n));

        for (auto& stage : lp)
        {
            stage += coef * (v - stage);
            v = stage;
        }

        out = v;
    }

    std::complex<double> out;

private:
    double w0, coef;
    std::complex<double> lp[4] {};
};

//==============================================================================
int main()
{
    char text[600];

    // 1. Mapping.
    {
        const auto n = echoMapping(-0.8), c = echoMapping(0.0), p = echoMapping(0.8);   // 80% of turn is the original far end
        const auto near = [](double a, double b) { return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b)); };
        const bool anchors = near(n.timeSeconds, 0.006) && near(c.timeSeconds, 0.045) && near(p.timeSeconds, 0.700)
                          && near(n.wetDb, -10.0) && near(c.wetDb, -22.0) && near(p.wetDb, -6.0)
                          && near(n.feedback, 0.15) && near(c.feedback, 0.12) && near(p.feedback, 0.82)
                          && near(n.loopHz, 12000.0) && near(c.loopHz, 8000.0) && near(p.loopHz, 3000.0)
                          && near(n.thickness, 1.0) && near(c.thickness, 0.0) && near(p.thickness, 0.0);

        double worst = 0;

        for (double k = -1.0; k < 1.0; k += 0.001)
        {
            const auto a = echoMapping(k), b = echoMapping(k + 0.001);
            worst = std::max({ worst, std::abs(b.timeSeconds / a.timeSeconds - 1.0), std::abs(b.loopHz / a.loopHz - 1.0),
                               std::abs(b.feedback / a.feedback - 1.0), std::abs(b.wanderAmount / a.wanderAmount - 1.0) });
        }

        std::snprintf(text, sizeof text,
            "1. Mapping anchors exact %d, largest change per 0.001 of knob %.2f%% (want under 1%%). Times at knob -45%%, 0%% and +45%%: %.1f, %.1f, %.1f ms; at -100%%, +100%%: %.1f and %.1f ms (headroom; feedback %.2f, wet %.1f dB)",
            anchors, worst * 100.0, echoMapping(-knobFor(0.6)).timeSeconds * 1000.0, echoMapping(0.0).timeSeconds * 1000.0, echoMapping(knobFor(0.6)).timeSeconds * 1000.0,
            echoMapping(-1.0).timeSeconds * 1000.0, echoMapping(1.0).timeSeconds * 1000.0, echoMapping(1.0).feedback, echoMapping(1.0).wetDb);
        report(text, anchors && worst < 0.01);
    }

    // 2. First reflection: right time, right level. An impulse's reflection spreads over a few
    //    samples when the delay is not a whole number, so the area and centre are measured.
    {
        bool ok = true;

        for (double knob : { -1.0, -0.5, 0.0, 0.5, 1.0 })
        {
            const auto s = echoMapping(knob);
            const long at = 1000;
            const auto out = render(knob, static_cast<long>(1.5 * fs), [&](long n) { return n == at ? 1.0f : 0.0f; });

            const double centre = (static_cast<double>(at)) + s.timeSeconds * fs;
            double area = 0, moment = 0;

            for (long i = static_cast<long>(centre) - 8; i <= static_cast<long>(centre) + 8; ++i)
            {
                area += out[static_cast<size_t>(i)];
                moment += out[static_cast<size_t>(i)] * static_cast<double>(i);
            }

            const double wantLevel = std::pow(10.0, s.wetDb / 20.0);
            const double timeError = std::abs(moment / area - centre);
            const double levelError = std::abs(db(area / wantLevel));

            std::snprintf(text, sizeof text,
                "2. Knob %+.1f: first reflection at %.2f ms (want %.2f), level %.2f dB (want %.2f), errors %.3f samples and %.3f dB",
                knob, (moment / area - at) / fs * 1000.0, s.timeSeconds * 1000.0, db(area), s.wetDb, timeError, levelError);
            const bool good = timeError < 0.2 && levelError < 0.1;
            report(text, good);
            ok = ok && good;
        }
    }

    // 3. Each repeat is the previous one times the feedback.
    {
        for (double knob : { 0.0, 0.5, 1.0 })
        {
            const auto s = echoMapping(knob);
            const long burstStart = 2000, burstLength = static_cast<long>(0.030 * fs);

            const auto out = render(knob, static_cast<long>(4.0 * fs), [&](long n) {
                return (n >= burstStart && n < burstStart + burstLength)
                    ? static_cast<float>(0.05 * std::sin(2.0 * pi * 200.0 * static_cast<double>(n - burstStart) / fs)) : 0.0f; });

            const auto windowRms = [&](int k)
            {
                const long from = burstStart + static_cast<long>(k * s.timeSeconds * fs) + static_cast<long>(0.006 * fs);
                return rmsOf(out, from, from + static_cast<long>(0.018 * fs));
            };

            const double ratio = windowRms(2) / windowRms(1);
            std::snprintf(text, sizeof text,
                "3. Knob %+.1f: second repeat against the first %.3f (want about %.2f, the feedback)", knob, ratio, s.feedback);
            report(text, std::abs(ratio - s.feedback) < 0.03 + 0.05 * s.feedback);
        }
    }

    // 4. Repeats darken: the top of the spectrum shrinks with every pass at 5 o'clock.
    {
        Rng rng(4);
        const long burstStart = 2000, burstLength = static_cast<long>(0.100 * fs);
        std::vector<float> noise(static_cast<size_t>(burstLength));

        for (auto& v : noise)
            v = static_cast<float>(0.05 * rng.gaussian());

        const auto out = render(0.8, static_cast<long>(4.0 * fs), [&](long n) {
            return (n >= burstStart && n < burstStart + burstLength) ? noise[static_cast<size_t>(n - burstStart)] : 0.0f; });

        const auto highShare = [&](int k)
        {
            const long from = burstStart + static_cast<long>(k * 0.700 * fs) + static_cast<long>(0.010 * fs);
            double total = 0, diff = 0;

            for (long i = from; i < from + static_cast<long>(0.080 * fs); ++i)
            {
                const double x = out[static_cast<size_t>(i)], y = out[static_cast<size_t>(i + 1)];
                total += x * x;
                diff += (y - x) * (y - x);
            }

            return diff / total;
        };

        const double h1 = highShare(1), h2 = highShare(2), h3 = highShare(3);
        std::snprintf(text, sizeof text,
            "4. Top of the spectrum in repeats 1, 2, 3 at 5 o'clock (first-difference share, knob +80%%): %.3f, %.3f, %.3f (want each under 0.75 of the one before)", h1, h2, h3);
        report(text, h2 < 0.75 * h1 && h3 < 0.75 * h2);
    }

    // 5. Stability: full-scale noise with the knob jumping, then silence. The loop gain is below 1.
    {
        Rng rng(8), jump(2);
        EchoEngine e;
        e.prepare(fs);
        e.setKnob(1.0);
        e.reset();

        bool finite = true;
        double peak = 0;

        for (long n = 0; n < static_cast<long>(60 * fs); ++n)
        {
            if (n % static_cast<long>(3 * fs) == 0)
                e.setKnob(0.5 + 0.5 * jump.uniform());

            float l = static_cast<float>(2.0 * rng.uniform() - 1.0), r = static_cast<float>(2.0 * rng.uniform() - 1.0);
            e.processStereo(l, r, 0.0);
            finite = finite && std::isfinite(l) && std::isfinite(r);
            peak = std::max({ peak, static_cast<double>(std::abs(l)), static_cast<double>(std::abs(r)) });
        }

        e.setKnob(1.0);

        double tail = 0;

        for (long n = 0; n < static_cast<long>(70 * fs); ++n)
        {
            float l = 0.0f, r = 0.0f;
            e.processStereo(l, r, 0.0);

            if (n >= static_cast<long>(69 * fs))
                tail = std::max(tail, static_cast<double>(std::max(std::abs(l), std::abs(r))));
        }

        std::snprintf(text, sizeof text,
            "5. Full-scale noise for 60 s with the knob jumping between 3 and 5 o'clock: finite %d, peak %.2f (want under 4). After 70 s of silence the largest sample is %.1e (want under 1e-3; the feedback tops out at 0.90)",
            finite, peak, tail);
        report(text, finite && peak < 4.0 && tail < 1e-3);
    }

    // 6. Silence in gives exactly silence out.
    {
        bool silent = true;

        for (double knob : { -1.0, -0.4, 0.0, 0.4, 1.0 })
        {
            const auto out = render(knob, static_cast<long>(10 * fs), [](long) { return 0.0f; });

            for (float v : out)
                silent = silent && v == 0.0f;
        }

        report("6. Silence in gives exactly silence out at five knob positions", silent);
    }

    // 7. Time slides, slope-limited so it never reverses the tape.
    {
        EchoEngine e;
        e.prepare(fs);
        e.setKnob(0.0);
        e.reset();
        e.setKnob(1.0);

        double previous = e.currentTimeSeconds(), steepest = 0;

        for (long n = 0; n < static_cast<long>(5 * fs); ++n)
        {
            float l = 0, r = 0;
            e.processStereo(l, r, 0.0);
            steepest = std::max(steepest, std::abs(e.currentTimeSeconds() - previous) * fs);
            previous = e.currentTimeSeconds();
        }

        const double finalTime = e.currentTimeSeconds();

        // A small move: time to cover 63% of it.
        EchoEngine g;
        g.prepare(fs);
        g.setKnob(0.0);
        g.reset();
        g.setKnob(0.1);

        const double from = g.currentTimeSeconds(), to = echoMapping(0.1).timeSeconds;
        double tau = -1;

        for (long n = 0; n < static_cast<long>(2 * fs) && tau < 0; ++n)
        {
            float l = 0, r = 0;
            g.processStereo(l, r, 0.0);

            if (g.currentTimeSeconds() >= from + 0.632 * (to - from))
                tau = static_cast<double>(n) / fs;
        }

        std::snprintf(text, sizeof text,
            "7. Knob jump from 0%% to +100%%: steepest slide %.3f s per second (limit 0.5), arrives at %.1f ms (want the mapped %.1f). A small move covers 63%% in %.0f ms (want 100 to 300)",
            steepest, finalTime * 1000.0, echoMapping(1.0).timeSeconds * 1000.0, tau * 1000.0);
        report(text, steepest <= echoMaxSlope * (1.0 + 1e-6) && std::abs(finalTime - echoMapping(1.0).timeSeconds) < 0.001 && tau > 0.10 && tau < 0.30);
    }

    // 8. Repeats pick up Wander's movement. Tone bursts every 5 s through Wander's real motion at 5 o'clock.
    {
        WanderEngine w;
        w.prepare(fs, 123);
        w.setKnob(0.8);

        EchoEngine e;
        e.prepare(fs);
        e.setKnob(0.8);
        e.reset();

        Demod d(fs, 1000.0);
        const double w0 = 2.0 * pi * 1000.0 / fs;
        const double T = 0.700;
        std::vector<double> sq(4, 0.0);
        std::vector<long> count(4, 0);
        std::complex<double> prev(1, 0);

        const long total = static_cast<long>(1200 * fs);

        for (long n = 0; n < total; ++n)
        {
            const double t = std::fmod(static_cast<double>(n) / fs, 20.0);
            const float x = t < 0.4 ? static_cast<float>(0.2 * std::sin(w0 * static_cast<double>(n))) : 0.0f;

            float wl = 0, wr = 0;
            w.processStereo(wl, wr);

            float l = x, r = x;
            e.processStereo(l, r, w.currentOffsetSeconds());
            d.push(l, n);

            if (n % 48 == 0)
            {
                if (n > static_cast<long>(30 * fs))
                {
                    for (int k = 0; k < 4; ++k)
                    {
                        // The burst, then repeats 1, 2 and 3. Read the middle of each.
                        const double begin = k * T + 0.08, end = k * T + 0.32;

                        if (t >= begin && t < end)
                        {
                            const double f = 1000.0 + std::arg(d.out * std::conj(prev)) / (2.0 * pi * 0.001);
                            const double cents = 1200.0 * std::log2(f / 1000.0);
                            sq[static_cast<size_t>(k)] += cents * cents;
                            ++count[static_cast<size_t>(k)];
                        }
                    }
                }

                prev = d.out;
            }
        }

        double rms[4];

        for (size_t k = 0; k < 4; ++k)
            rms[k] = std::sqrt(sq[k] / static_cast<double>(std::max(1L, count[k])));

        std::snprintf(text, sizeof text,
            "8. Pitch movement of the tone and of repeats 1, 2, 3 at 5 o'clock with Wander at 5 o'clock: %.2f, %.2f, %.2f, %.2f cents RMS (want the tone near 0, each repeat under 6 and none growing: on a tape the passes cancel, so a repeat differs from the original by the speed now against then)",
            rms[0], rms[1], rms[2], rms[3]);
        report(text, rms[0] < 0.3 && rms[1] < 6.0 && rms[2] < 6.0 && rms[3] < 6.0 && rms[3] < 1.5 * rms[1]);
    }

    // 9. No clicks while the knob sweeps from the narrowest to the widest setting. A small tone keeps the
    //    feedback loop linear, so the output is a sum of sines whose level swings smoothly as the
    //    reflections sweep through comb peaks and nulls. A smooth sine keeps its third difference at
    //    w^3 times its level. A jump in the delay time would put a spike far above that.
    {
        EchoEngine e;
        e.prepare(fs);
        e.setKnob(-1.0);
        e.reset();

        const double w = 2.0 * pi * 1000.0 / fs;
        std::vector<float> y;
        y.reserve(static_cast<size_t>(30 * fs));

        for (long n = 0; n < static_cast<long>(30 * fs); ++n)
        {
            e.setKnob(-1.0 + 2.0 * static_cast<double>(n) / (30.0 * fs));

            float l = static_cast<float>(0.01 * std::sin(w * static_cast<double>(n))), r = l;
            e.processStereo(l, r, 0.0);
            y.push_back(l);
        }

        double worst = 0, local = 0;
        const size_t reach = 1000;

        for (size_t n = 100000; n + reach < y.size(); ++n)
        {
            // The loudest the signal gets nearby, refreshed every 64 samples to keep the cost down.
            if (n % 64 == 0 || local == 0.0)
            {
                local = 0;

                for (size_t k = n - reach; k <= n + reach; ++k)
                    local = std::max(local, static_cast<double>(std::abs(y[k])));
            }

            const double d3 = std::abs(static_cast<double>(y[n + 2]) - 3.0 * y[n + 1] + 3.0 * y[n] - y[n - 1]);
            worst = std::max(worst, d3 / (w * w * w * local));
        }

        std::snprintf(text, sizeof text,
            "9. Largest third difference during a 30 s sweep, against that of a pure 1 kHz sine at the nearby peak level: %.2fx (want under 1.5x; a jump in delay time would read many times more)", worst);
        report(text, worst < 1.5);
    }

    // 10. The faint ghost near 7 o'clock: dark, smeared, 0.55 s after the sound, -30 dB at 7 o'clock, absent from 12 o'clock.
    {
        const long burstStart = 2000, burstLength = static_cast<long>(0.030 * fs);
        const auto tone = [&](long n) {
            return (n >= burstStart && n < burstStart + burstLength)
                ? static_cast<float>(0.05 * std::sin(2.0 * pi * 200.0 * static_cast<double>(n - burstStart) / fs)) : 0.0f; };

        double burstEnergy = 0;

        for (long n = burstStart; n < burstStart + burstLength; ++n)
            burstEnergy += static_cast<double>(tone(n)) * tone(n);

        const auto ghostEnergyDb = [&](double knob)
        {
            const auto out = render(knob, static_cast<long>(2.0 * fs), tone);
            double e = 0;

            for (long i = burstStart + static_cast<long>(0.540 * fs); i < burstStart + static_cast<long>(0.640 * fs); ++i)
                e += static_cast<double>(out[static_cast<size_t>(i)]) * out[static_cast<size_t>(i)];

            return 10.0 * std::log10(std::max(e / burstEnergy, 1e-30));
        };

        const double atSeven = ghostEnergyDb(-0.8), atNine = ghostEnergyDb(-knobFor(0.6)), atTwelve = ghostEnergyDb(0.0), atThree = ghostEnergyDb(0.8);
        const double headroomEnergy = ghostEnergyDb(-1.0), headroomWant = 20.0 * std::log10(echoMapping(-1.0).bleed);

        // Dark: a noise burst loses top in the ghost.
        Rng rng(14);
        std::vector<float> noise(static_cast<size_t>(0.100 * fs));

        for (auto& v : noise)
            v = static_cast<float>(0.05 * rng.gaussian());

        const auto out = render(-0.8, static_cast<long>(2.0 * fs), [&](long n) {
            return (n >= burstStart && n < burstStart + static_cast<long>(noise.size())) ? noise[static_cast<size_t>(n - burstStart)] : 0.0f; });

        const auto highShare = [&](long from, long length)
        {
            double total = 0, diff = 0;

            for (long i = from; i < from + length; ++i)
            {
                const double x = out[static_cast<size_t>(i)], y = out[static_cast<size_t>(i + 1)];
                total += x * x;
                diff += (y - x) * (y - x);
            }

            return diff / total;
        };

        // The direct burst has the thickening taps on it, so compare the ghost with the raw noise.
        double rawTotal = 0, rawDiff = 0;

        for (size_t i = 0; i + 1 < noise.size(); ++i)
        {
            rawTotal += static_cast<double>(noise[i]) * noise[i];
            rawDiff += (static_cast<double>(noise[i + 1]) - noise[i]) * (static_cast<double>(noise[i + 1]) - noise[i]);
        }

        const double raw = rawDiff / rawTotal;
        const double ghost = highShare(burstStart + static_cast<long>(0.555 * fs), static_cast<long>(0.080 * fs));

        std::snprintf(text, sizeof text,
            "10. Ghost energy against the sound at knob -80%%, -45%%, 0%% and +80%%: %.1f dB, %.1f dB, %.0f dB, %.0f dB (want -30.0, -38.9, below -100 and below -100). Top of the spectrum in the ghost %.3f against %.3f in the sound (want under 0.5 of it). Headroom at knob -100%%: %.1f dB (want %.1f)",
            atSeven, atNine, atTwelve, atThree, ghost, raw, headroomEnergy, headroomWant);
        report(text, std::abs(atSeven + 30.0) < 1.0 && std::abs(atNine + 38.9) < 1.0 && atTwelve < -100.0 && atThree < -100.0 && ghost < 0.5 * raw && std::abs(headroomEnergy - headroomWant) < 1.0);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
