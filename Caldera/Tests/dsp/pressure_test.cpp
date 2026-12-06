#include "../../Source/Heat.h"
#include "../../Source/OrganicMod.h"
#include "../../Source/Pressure.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace caldera;

static int fails = 0;
static const double kPi = 3.14159265358979323846;
static const double fs = 48000.0;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

static double toDb(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-15)); }

static double knobFor(double p) { return 0.5 * (p + 1.0); }

// Pressure, then Heat with Pressure's shapers inside it, dual mono, with no makeup.
struct Chain
{
    PressureEngine pressure;
    HeatEngine heat;
    PressureShaper shaper;

    Chain(double knob, bool oversampling = true)
    {
        pressure.prepare(fs);
        heat.prepare(fs);
        heat.setOversampling(oversampling);
        setKnob(knob);
    }

    void setKnob(double knob)
    {
        const PressureControls c = pressureMapping(knob);
        pressure.setControls(c);
        shaper = c.shaper;
    }

    double process(double x) noexcept
    {
        float l = static_cast<float>(x), r = l;
        pressure.processStereo(l, r);
        return heat.process(0, static_cast<double>(l), shaper);
    }
};

static double amplitudeAt(const std::vector<double>& x, double hz, size_t from, size_t to)
{
    double re = 0, im = 0;

    for (size_t i = from; i < to; ++i)
    {
        const double w = 2.0 * kPi * hz * static_cast<double>(i) / fs;
        re += x[i] * std::cos(w);
        im += x[i] * std::sin(w);
    }

    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(to - from);
}

static double rmsOf(const std::vector<double>& x, size_t from, size_t to)
{
    double s = 0;

    for (size_t i = from; i < to; ++i)
        s += x[i] * x[i];

    return std::sqrt(s / static_cast<double>(to - from));
}

static std::vector<double> pinkNoise(size_t n, double rms, std::uint64_t seed)
{
    Rng rng;
    rng.reseed(seed);

    std::vector<double> x(n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;

    for (size_t i = 0; i < n; ++i)
    {
        const double w = rng.gaussian();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        x[i] = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
        b6 = w * 0.115926;
    }

    const double scale = rms / rmsOf(x, 0, n);

    for (auto& v : x)
        v *= scale;

    return x;
}

static std::vector<double> sineThrough(Chain& c, double hz, double amp, size_t n)
{
    std::vector<double> y(n);

    for (size_t i = 0; i < n; ++i)
        y[i] = c.process(amp * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs));

    return y;
}

// The level the chain needs to put back, in dB, for pink noise at -18 dBFS RMS to leave as loud as it came.
static double makeupNeededDb(double knob, const std::vector<double>& in)
{
    Chain c(knob);
    std::vector<double> y(in.size());

    for (size_t i = 0; i < in.size(); ++i)
        y[i] = c.process(in[i]);

    const size_t from = 2 * static_cast<size_t>(fs);
    return toDb(rmsOf(in, from, in.size()) / rmsOf(y, from, in.size()));
}

#include "../../Source/Makeup.h"

int main()
{
    const size_t second = static_cast<size_t>(fs);
    char text[700];
    const auto pink = pinkNoise(20 * second, std::pow(10.0, -18.0 / 20.0), 5);

    // 1. Simmer is untouched: the knob at 12 o'clock gives exactly what the first Simmer build gave.
    {
        PressureEngine oldP;
        oldP.prepare(fs);
        HeatEngine oldH;
        oldH.prepare(fs);
        Chain now(0.5);
        double worst = 0;

        for (size_t i = 0; i < 10 * second; ++i)
        {
            float l = static_cast<float>(pink[i]), r = l;
            oldP.processStereo(l, r);
            const double a = oldH.process(0, static_cast<double>(l));
            const double b = now.process(pink[i]);
            worst = std::max(worst, std::abs(a - b));
        }

        std::snprintf(text, sizeof text, "1. Knob at 12 o'clock against the first Simmer build, 10 s of pink noise: largest difference %.1e (want exactly 0)", worst);
        report(text, worst == 0.0);
    }

    // 2. What the knob does at 80% of turn against the reference table.
    {
        const PressureControls im = pressureMapping(knobFor(-0.8)), ru = pressureMapping(knobFor(0.8));
        std::snprintf(text, sizeof text,
            "2. Implosion at 80%% of turn: threshold %.1f dBFS, ratio %.2f, attack %.2f ms, release %.1f ms, fold level %.3f, pre-makeup %+.1f dB (want -36, 12, 0.5, 40, 0.25). "
            "Rupture: ratio %.2f, attack %.1f ms, pre-drive %.1f dB, transient boost %.1f dB, clip amount %.2f, clip knee %.1f dB, pre-makeup %+.2f dB (want 1.1, 30, 18, 3, 1, 0)",
            im.comp.thresholdDb, im.comp.ratio, 1000 * im.comp.attackSeconds, 1000 * im.comp.releaseSeconds, im.shaper.foldLevel, im.preMakeupDb,
            ru.comp.ratio, 1000 * ru.comp.attackSeconds, ru.predriveDb, ru.transientBoostDb, ru.shaper.clipAmount, ru.shaper.clipKneeDb, ru.preMakeupDb);
        report(text,
               std::abs(im.comp.thresholdDb + 36.0) < 0.01 && std::abs(im.comp.ratio - 12.0) < 0.01
            && std::abs(1000 * im.comp.attackSeconds - 0.5) < 0.01 && std::abs(1000 * im.comp.releaseSeconds - 40.0) < 0.1
            && std::abs(im.shaper.foldLevel - 0.25) < 0.01 && im.shaper.clipAmount == 0.0 && im.predriveDb == 0.0
            && std::abs(ru.comp.ratio - 1.1) < 0.01 && std::abs(1000 * ru.comp.attackSeconds - 30.0) < 0.1
            && std::abs(ru.predriveDb - 18.0) < 0.01 && std::abs(ru.transientBoostDb - 3.0) < 0.01
            && ru.shaper.clipAmount == 1.0 && ru.shaper.clipKneeDb == 0.0 && ru.shaper.foldLevel == 1.0);
    }

    // 3. The knob is smooth: no setting jumps between neighbouring knob positions, and the first step off 12 o'clock is tiny.
    {
        double worstStep = 0, firstStep = 0;
        PressureControls last = pressureMapping(0.0);

        const auto fields = [](const PressureControls& c)
        {
            return std::array<double, 10> {
                c.comp.thresholdDb / 40.0, std::log(c.comp.ratio) / std::log(12.0), std::log(c.comp.attackSeconds / 0.010) / std::log(50.0),
                std::log(c.comp.releaseSeconds / 0.120) / std::log(3.0), c.shaper.foldLevel, c.predriveDb / 18.0,
                c.transientBoostDb / 3.0, c.shaper.clipAmount, c.shaper.clipKneeDb / 12.0, c.preMakeupDb / 20.0 };
        };

        for (int i = 1; i <= 1000; ++i)
        {
            const PressureControls now = pressureMapping(i / 1000.0);
            const auto a = fields(last), b = fields(now);

            for (size_t k = 0; k < a.size(); ++k)
            {
                const double d = std::abs(b[k] - a[k]);
                worstStep = std::max(worstStep, d);

                if (i == 501 || i == 499)
                    firstStep = std::max(firstStep, d);
            }

            last = now;
        }

        std::snprintf(text, sizeof text,
            "3. Largest change in any setting per 0.001 of knob: %.4f of its span (want under 0.04). First step away from 12 o'clock: %.5f (want under 0.01; the clipper's amount rises fastest)", worstStep, firstStep);
        report(text, worstStep < 0.04 && firstStep < 0.01);
    }

    // 4. Implosion's compressor: steady curve against the formula, and its attack and release times.
    {
        const PressureControls c = pressureMapping(knobFor(-0.8));
        double worst = 0;

        for (double level : { -50.0, -40.0, -36.0, -30.0, -20.0, -10.0, 0.0 })
        {
            PressureEngine p;
            p.prepare(fs);
            p.setControls(c);
            float l = 0, r = 0;

            for (size_t i = 0; i < 2 * second; ++i)
            {
                l = r = static_cast<float>(std::pow(10.0, level / 20.0));
                p.processStereo(l, r);
            }

            worst = std::max(worst, std::abs(p.gainReductionDb() - pressureGainReductionDb(c.comp, level)));
        }

        PressureEngine p;
        p.prepare(fs);
        p.setControls(c);
        const double final = pressureGainReductionDb(c.comp, -6.0);
        double attackMs = -1, releaseMs = -1;
        float l, r;

        for (size_t i = 0; i < second; ++i)
        {
            l = r = static_cast<float>(std::pow(10.0, -6.0 / 20.0));
            p.processStereo(l, r);

            if (attackMs < 0 && p.gainReductionDb() <= 0.632 * final)
                attackMs = 1000.0 * static_cast<double>(i + 1) / fs;
        }

        const double held = p.gainReductionDb();

        for (size_t i = 0; i < second; ++i)
        {
            l = r = 0.0f;
            p.processStereo(l, r);

            if (releaseMs < 0 && p.gainReductionDb() >= 0.368 * held)
                releaseMs = 1000.0 * static_cast<double>(i + 1) / fs;
        }

        std::snprintf(text, sizeof text,
            "4. Implosion at 80%% of turn: steady curve within %.4f dB of the formula (want 0.01), reduction at -6 dBFS %.1f dB, attack to 63%% %.2f ms (want 0.5), release to 37%% %.1f ms (the release time is 40 ms, and the detector letting go adds to what you hear: want 40 to 80)",
            worst, -final, attackMs, releaseMs);
        report(text, worst < 0.01 && std::abs(attackMs - 0.5) < 0.1 && releaseMs > 40.0 && releaseMs < 80.0);
    }

    // 5. Rupture's compressor attack, with a ratio close to 1: 63% in 30 ms.
    {
        const PressureControls c = pressureMapping(knobFor(0.8));
        PressureEngine p;
        p.prepare(fs);
        p.setControls(c);
        const double final = pressureGainReductionDb(c.comp, -2.0);
        double attackMs = -1;

        for (size_t i = 0; i < second; ++i)
        {
            float l = static_cast<float>(std::pow(10.0, -2.0 / 20.0)), r = l;
            p.processStereo(l, r);

            if (attackMs < 0 && p.gainReductionDb() <= 0.632 * final)
                attackMs = 1000.0 * static_cast<double>(i + 1) / fs;
        }

        std::snprintf(text, sizeof text, "5. Rupture at 80%% of turn: attack to 63%% takes %.1f ms (want 30)", attackMs);
        report(text, std::abs(attackMs - 30.0) < 3.0);
    }

    // 6. The folder: identity inside the fold level, reflection outside, never above the fold level.
    {
        PressureShaper s;
        s.foldLevel = 0.5;
        double worstInside = 0, highest = 0;
        bool monotone = true;
        double previous = 0;

        for (int i = -2000; i <= 2000; ++i)
        {
            const double x = i / 1000.0, y = s(x);

            if (std::abs(x) <= 0.5)
                worstInside = std::max(worstInside, std::abs(y - x));

            highest = std::max(highest, std::abs(y));

            if (i >= 0 && i <= 500)
            {
                monotone = monotone && y >= previous;
                previous = y;
            }
        }

        const bool reflects = std::abs(s(0.75) - 0.25) < 1e-12 && std::abs(s(1.0) - 0.0) < 1e-12 && std::abs(s(-0.75) + 0.25) < 1e-12
                           && std::abs(s(1.25) + 0.25) < 1e-12;
        std::snprintf(text, sizeof text,
            "6. Fold at level 0.5: identity inside to %.1e, highest output %.4f (want 0.5), 0.75 gives %.2f, 1.0 gives %.2f, 1.25 gives %.2f (want 0.25, 0, -0.25)",
            worstInside, highest, s(0.75), s(1.0), s(1.25));
        report(text, worstInside < 1e-12 && highest <= 0.5 + 1e-12 && monotone && reflects);
    }

    // 7. The clipper: hard and asymmetric at the far end, soft at first, and exactly nothing at 12 o'clock.
    {
        const PressureShaper hard = pressureMapping(knobFor(0.8)).shaper;
        const PressureShaper mild = pressureMapping(knobFor(0.15)).shaper;
        const PressureShaper none = pressureMapping(0.5).shaper;
        const bool ok = std::abs(hard(2.0) - 0.75) < 1e-12 && std::abs(hard(-2.0) + 0.60) < 1e-12 && std::abs(hard(0.7) - 0.7) < 1e-12
                     && std::abs(hard(-0.55) + 0.55) < 1e-12 && ! none.active() && none(0.9) == 0.9
                     && mild.clipKneeDb > 5.0 && mild.clipAmount < 0.5 && mild(2.0) > 0.0 && mild(2.0) < 2.0;
        std::snprintf(text, sizeof text,
            "7. Clipper at 80%%: 2.0 gives %.3f, -2.0 gives %.3f, 0.7 gives %.3f (want 0.75, -0.60, 0.7). At 57%% of turn: amount %.2f, knee %.1f dB. At 12 o'clock inactive %d",
            hard(2.0), hard(-2.0), hard(0.7), mild.clipAmount, mild.clipKneeDb, ! none.active());
        report(text, ok);
    }

    // 8. Rupture's pre-drive: a tiny signal gains the set drive plus the pre-makeup, with no compression.
    {
        const PressureControls c = pressureMapping(knobFor(0.8));
        Chain chain(knobFor(0.8));
        const double A = std::pow(10.0, -60.0 / 20.0);
        const auto y = sineThrough(chain, 1000.0, A, 2 * second);
        const double gain = toDb(amplitudeAt(y, 1000.0, second, 2 * second) / A);
        std::snprintf(text, sizeof text, "8. Rupture at 80%%, -60 dBFS sine: gain %.2f dB (want %.2f = pre-drive plus pre-makeup)", gain, c.predriveDb + c.preMakeupDb);
        report(text, std::abs(gain - (c.predriveDb + c.preMakeupDb)) < 0.05);
    }

    // 9. Transient emphasis, found by running the same controls with and without it: a burst gets up to the boost,
    //    a steady tone almost none, and it is exactly nothing at 12 o'clock and in Implosion.
    {
        auto burst = [&](double knob, double& steadyDb)
        {
            PressureEngine with, without;
            with.prepare(fs);
            without.prepare(fs);
            PressureControls c = pressureMapping(knob);
            with.setControls(c);
            c.transientBoostDb = 0.0;
            without.setControls(c);

            const double A = std::pow(10.0, -24.0 / 20.0);
            double peak = 0, steady = 0;

            for (size_t i = 0; i < 2 * second; ++i)
            {
                const double on = i >= second / 2 ? 1.0 : 0.0;
                const double x = on * A * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / fs);
                float l = static_cast<float>(x), r = l, l2 = l, r2 = l;
                with.processStereo(l, r);
                without.processStereo(l2, r2);

                if (std::abs(x) > 0.5 * A)
                {
                    const double ratio = std::abs(static_cast<double>(l) / static_cast<double>(l2));

                    if (i >= second / 2 && i < second / 2 + 1200)
                        peak = std::max(peak, ratio);

                    if (i >= 3 * second / 2)
                        steady = std::max(steady, ratio);
                }
            }

            steadyDb = toDb(steady);
            return toDb(peak);
        };

        double steadyRu, steadyIm, steadySim;
        const double burstRu = burst(knobFor(0.8), steadyRu);
        const double burstIm = burst(knobFor(-0.8), steadyIm);
        const double burstSim = burst(0.5, steadySim);
        std::snprintf(text, sizeof text,
            "9. Transient boost on a -24 dBFS burst: Rupture 80%% gives %.2f dB on the attack and %.2f dB once steady (want about 3 and under 0.6). Implosion %.2f dB, Simmer %.2f dB (want 0)",
            burstRu, steadyRu, burstIm, burstSim);
        report(text, burstRu > 2.0 && burstRu < 3.2 && steadyRu < 0.6 && burstIm == 0.0 && burstSim == 0.0);
    }

    // 10. Aliasing with the folder and the clipper working: 11 kHz at -12 dBFS. Lines at 15, 7 and 19 kHz are folded harmonics.
    {
        for (double p : { -0.8, 0.8 })
        {
            double worst[2];

            for (int o = 0; o < 2; ++o)
            {
                Chain c(knobFor(p), o == 1);
                const auto y = sineThrough(c, 11000.0, std::pow(10.0, -12.0 / 20.0), 2 * second);
                const double f1 = amplitudeAt(y, 11000.0, second, 2 * second);
                worst[o] = toDb(std::max({ amplitudeAt(y, 15000.0, second, 2 * second), amplitudeAt(y, 7000.0, second, 2 * second),
                                           amplitudeAt(y, 19000.0, second, 2 * second) }) / f1);
            }

            std::snprintf(text, sizeof text,
                "10. Aliasing, 11 kHz at -12 dBFS, %s at 80%%: worst folded line %.1f dB with 4x and %.1f dB without (want 4x at least 20 dB better)",
                p < 0 ? "Implosion" : "Rupture", worst[1], worst[0]);
            report(text, worst[1] < worst[0] - 20.0);
        }
    }

    // 11. How often the folder works on pink noise at -18 dBFS RMS in Implosion, at 80% of turn and at the end of the knob.
    {
        double frac[2], level[2], rmsAfter[2];
        const double knobs[2] = { knobFor(-0.8), 0.0 };

        for (int k = 0; k < 2; ++k)
        {
            const PressureControls c = pressureMapping(knobs[k]);
            PressureEngine p;
            p.prepare(fs);
            p.setControls(c);
            size_t over = 0, n = 0;
            double sumSq = 0;
            level[k] = c.shaper.foldLevel;

            for (size_t i = 2 * second; i < pink.size(); ++i)
            {
                float l = static_cast<float>(pink[i]), r = l;
                p.processStereo(l, r);

                if (i >= 4 * second)
                {
                    ++n;
                    sumSq += static_cast<double>(l) * l;

                    if (std::abs(l) > c.shaper.foldLevel)
                        ++over;
                }
            }

            frac[k] = 100.0 * static_cast<double>(over) / static_cast<double>(n);
            rmsAfter[k] = toDb(std::sqrt(sumSq / static_cast<double>(n)));
        }

        std::snprintf(text, sizeof text,
            "11. Implosion on pink noise at -18 dBFS RMS: after the compressor the RMS is %.1f dBFS. At 80%% of turn %.2f%% of samples reach the fold level of %.2f, at the end of the knob %.1f%% reach %.2f. Reported only",
            rmsAfter[0], frac[0], level[0], frac[1], level[1]);
        report(text, true);
    }

    // 12. Makeup: the baked table brings pink noise at -18 dBFS RMS to within 1 dB at every knob position, including between table points.
    {
        double worst = 0, worstAt = 0;
        double at80Left = 0, at80Right = 0;

        for (int i = 0; i <= 40; ++i)
        {
            const double knob = i / 40.0;
            const double residual = makeupNeededDb(knob, pink) - makeupDb(knob);

            if (std::abs(residual) > worst)
            {
                worst = std::abs(residual);
                worstAt = knob;
            }

            if (i == 2) at80Left = makeupDb(knob);
            if (i == 38) at80Right = makeupDb(knob);
        }

        std::snprintf(text, sizeof text,
            "12. Makeup table against pink noise at -18 dBFS RMS: worst miss %.2f dB at knob %.3f (want under 1.0). Makeup at 80%% of turn: Implosion %+.1f dB, Rupture %+.1f dB, Simmer %+.1f dB",
            worst, worstAt, at80Left, at80Right, makeupDb(0.5));
        report(text, worst < 1.0 && std::abs(makeupDb(0.5) - simmerMakeupDb) < 1e-9);
    }

    // 13. Silence in gives exactly silence out at every position, and full-scale noise stays finite and bounded.
    {
        bool silent = true, finite = true;
        double highest = 0;
        Rng rng;
        rng.reseed(3);

        for (double p : { -1.0, -0.8, -0.4, 0.0, 0.4, 0.8, 1.0 })
        {
            Chain c(knobFor(p));
            double peak = 0;

            for (size_t i = 0; i < second; ++i)
                peak = std::max(peak, std::abs(c.process(0.0)));

            silent = silent && peak == 0.0;

            Chain d(knobFor(p));

            for (size_t i = 0; i < 20 * second; ++i)
            {
                const double v = d.process(std::max(-1.0, std::min(1.0, rng.gaussian() * 0.6))) * std::pow(10.0, makeupDb(knobFor(p)) / 20.0);
                finite = finite && std::isfinite(v);
                highest = std::max(highest, std::abs(v));
            }
        }

        std::snprintf(text, sizeof text,
            "13. Silence in gives exactly silence out at seven positions: %d. 20 s of full-scale noise at each: all finite %d, highest peak %.3f with makeup (want under 1.5; the output soft clip holds 1.0)",
            silent, finite, highest);
        report(text, silent && finite && highest < 1.5);
    }

    // 14. No DC left by the clipper's asymmetry: mean of a loud 220 Hz sine at both extremes.
    {
        double worst = 0;

        for (double p : { -1.0, 1.0 })
        {
            Chain c(knobFor(p));
            const auto y = sineThrough(c, 220.0, 0.5, 4 * second);
            double mean = 0;

            for (size_t i = 3 * second; i < 4 * second; ++i)
                mean += y[i];

            worst = std::max(worst, std::abs(mean / static_cast<double>(second)));
        }

        std::snprintf(text, sizeof text, "14. Mean output of a 0.5 sine at both extremes: %.2e (want under 1e-3)", worst);
        report(text, worst < 1e-3);
    }

    // 15. Cost with Rupture and Implosion at their extremes.
    {
        for (double p : { -1.0, 1.0 })
        {
            Chain c(knobFor(p));
            double sum = 0;
            const auto t0 = std::chrono::steady_clock::now();

            for (size_t i = 0; i < 20 * second; ++i)
                sum += c.process(0.3 * std::sin(0.05 * static_cast<double>(i)));

            const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::snprintf(text, sizeof text, "15. %s extreme, one channel, 20 s of audio in %.3f s: about %.2f%% of one core per stereo instance (checksum %.1f)",
                          p < 0 ? "Implosion" : "Rupture", used, 2.0 * 100.0 * used / 20.0, sum);
            report(text, true);
        }
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
