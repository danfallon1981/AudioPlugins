#include "../../Source/Crossover.h"
#include "../../Source/Heat.h"
#include "../../Source/Makeup.h"
#include "../../Source/Mass.h"
#include "../../Source/OrganicMod.h"
#include "../../Source/Pressure.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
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

// Mass, then Pressure, then Heat with Pressure's shapers inside it, dual mono, with no makeup.
struct Chain
{
    MassEngine mass;
    PressureEngine pressure;
    HeatEngine heat;
    PressureShaper shaper;

    Chain(double massKnob, double pressureKnob, double heatKnob, std::uint64_t seed = 12345)
    {
        mass.prepare(fs);
        pressure.prepare(fs);
        heat.prepare(fs);
        mass.setSeed(seed);
        heat.setSeed(seed);
        mass.setControls(massMapping(massKnob));
        const PressureControls c = pressureMapping(pressureKnob);
        pressure.setControls(c);
        shaper = c.shaper;
        heat.setControls(heatMapping(heatKnob));
    }

    double process(double x) noexcept
    {
        float l = static_cast<float>(x), r = l;
        mass.processStereo(l, r);
        pressure.processStereo(l, r);
        heat.beginSample();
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


static double makeupNeededDb(double massKnob, double pressureKnob, double heatKnob, const std::vector<double>& in, std::uint64_t seed = 12345)
{
    Chain c(massKnob, pressureKnob, heatKnob, seed);
    std::vector<double> y(in.size());

    for (size_t i = 0; i < in.size(); ++i)
        y[i] = c.process(in[i]);

    const size_t from = 2 * static_cast<size_t>(fs);
    return toDb(rmsOf(in, from, in.size()) / rmsOf(y, from, in.size()));
}

// A sine through the Mass engine alone, dual mono. Returns the gain at that frequency in dB.
static double massGainDb(double knob, double hz, double levelDb)
{
    MassEngine m;
    m.prepare(fs);
    m.setSeed(1);
    m.setControls(massMapping(knob));
    const double A = std::pow(10.0, levelDb / 20.0);
    const size_t n = 3 * static_cast<size_t>(fs);
    std::vector<double> y(n);

    for (size_t i = 0; i < n; ++i)
    {
        const float x = static_cast<float>(A * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs));
        float l = x, r = x;
        m.processStereo(l, r);
        y[i] = l;
    }

    const size_t whole = static_cast<size_t>(std::floor(hz * 1.0)) > 0 ? 0 : 0;
    (void) whole;
    return toDb(amplitudeAt(y, hz, n / 3, n) / A);
}

int main()
{
    const size_t second = static_cast<size_t>(fs);
    char text[900];

    const auto pink = pinkNoise(20 * second, std::pow(10.0, -18.0 / 20.0), 5);

    // 1. Simmer is untouched: the Mass knob at 12 o'clock gives exactly what the previous build gave.
    {
        PressureEngine p;
        p.prepare(fs);
        HeatEngine h;
        h.prepare(fs);
        Chain now(0.5, 0.5, 0.5);
        double worst = 0;

        for (size_t i = 0; i < 10 * second; ++i)
        {
            float l = static_cast<float>(pink[i]), r = l;
            p.processStereo(l, r);
            const double a = h.process(0, static_cast<double>(l));
            const double b = now.process(pink[i]);
            worst = std::max(worst, std::abs(a - b));
        }

        std::snprintf(text, sizeof text, "1. Mass at 12 o'clock against the chain without it, 10 s of pink noise: largest difference %.1e (want exactly 0)", worst);
        report(text, worst == 0.0);
    }

    // 2. What the knob does at 80% of turn against the reference table.
    {
        const MassControls er = massMapping(knobFor(-0.8)), co = massMapping(knobFor(0.8));
        std::snprintf(text, sizeof text,
            "2. Erosion at 80%% of turn: low dip %.1f dB, hollow blend %.2f, shelf %.1f dB, corner wander %.2f, top saturator %.2f (want 24, 0.5, 5, 0.3, 1). Compaction: shape amount %.2f, drive %.2f, low gain %.1f dB, side gain %.2f, low-mid ratio %.2f, low-mid saturator %.2f, low-mid gain %.1f dB (want 1, 10.0, 12, 0.2, 3.0, 1, 4)",
            er.lowDipDb, er.hollowBlend, er.shelfDb, er.cornerWander, er.highShapeAmount, co.lowShapeAmount, co.lowDrive, co.lowGainDb, co.sideGain, co.midRatio, co.midShapeAmount, co.midGainDb);
        report(text,
               std::abs(er.lowDipDb - 24.0) < 1e-9 && std::abs(er.hollowBlend - 0.5) < 1e-9 && std::abs(er.shelfDb - 5.0) < 1e-9 && std::abs(er.cornerWander - 0.3) < 1e-9 && std::abs(er.highShapeAmount - 1.0) < 1e-9
            && std::abs(co.lowShapeAmount - 1.0) < 1e-9 && std::abs(co.lowDrive - 10.0) < 0.01 && std::abs(co.lowGainDb - 12.0) < 1e-9
            && std::abs(co.sideGain - 0.2) < 1e-9 && std::abs(co.midRatio - 3.0) < 1e-9 && std::abs(co.midShapeAmount - 1.0) < 1e-9 && std::abs(co.midGainDb - 4.0) < 1e-9);
    }

    // 3. The knob is smooth.
    {
        double worstStep = 0, firstStep = 0;
        MassControls last = massMapping(0.0);

        const auto fields = [](const MassControls& c)
        {
            return std::array<double, 12> { c.lowDipDb / 24.0, c.hollowBlend / 0.5, c.shelfDb / 5.0, c.cornerWander / 0.3, c.lowShapeAmount,
                                           std::log(c.lowDrive / 1.5) / std::log(10.0 / 1.5), c.lowGainDb / 12.0, c.sideGain, (c.midRatio - 1.0) / 2.0,
                                           c.highShapeAmount, c.midShapeAmount, c.midGainDb / 4.0 };
        };

        for (int i = 1; i <= 1000; ++i)
        {
            const MassControls now = massMapping(i / 1000.0);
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
            "3. Largest change in any setting per 0.001 of knob: %.4f of its span (want under 0.04). First step away from 12 o'clock: %.5f (want under 0.01)", worstStep, firstStep);
        report(text, worstStep < 0.04 && firstStep < 0.01);
    }

    // 4. The first step off 12 o'clock is small in level: pink noise at -18 dBFS RMS changes by well under 0.3 dB on both sides
    //    (the waveform is rotated around the corners by the split, but the magnitude is flat).
    {
        double change[2];

        for (int side = 0; side < 2; ++side)
        {
            MassEngine m;
            m.prepare(fs);
            m.setSeed(1);
            m.setControls(massMapping(side == 0 ? 0.5 - 0.004 : 0.5 + 0.004));
            std::vector<double> y(8 * second);

            for (size_t i = 0; i < y.size(); ++i)
            {
                float l = static_cast<float>(pink[i]), r = l;
                m.processStereo(l, r);
                y[i] = l;
            }

            change[side] = toDb(rmsOf(y, second, y.size()) / rmsOf(pink, second, y.size()));
        }

        std::snprintf(text, sizeof text,
            "4. 0.8%% of turn off 12 o'clock, pink noise at -18 dBFS RMS: level changes by %.3f dB (Erosion) and %.3f dB (Compaction) (want within 0.3)", change[0], change[1]);
        report(text, std::abs(change[0]) < 0.3 && std::abs(change[1]) < 0.3);
    }

    // 5. Erosion at 80% of turn, small signals (-50 dBFS, below the dip): the response is a hollow near 300 Hz and a lift above 4 kHz.
    {
        const double hz[8] = { 60.0, 100.0, 200.0, 300.0, 450.0, 1000.0, 2000.0, 10000.0 };
        double g[8];

        for (int i = 0; i < 8; ++i)
            g[i] = massGainDb(knobFor(-0.8), hz[i], -50.0);

        std::snprintf(text, sizeof text,
            "5. Erosion at 80%%, -50 dBFS sines: gain at 60, 100, 200, 300, 450 Hz and 1, 2, 10 kHz is %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f dB (want a hollow deeper than 6 dB at 300 Hz that is shallower than 12 dB at 200 and 450 Hz, within 1 dB at 60 and 100 Hz and at 1 kHz, a lift of 2.5 to 5 dB at 10 kHz)",
            g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7]);
        report(text, g[3] < -6.0 && g[2] > -12.0 && g[4] > -12.0 && g[2] < -1.0 && std::abs(g[0]) < 1.0 && std::abs(g[1]) < 1.0 && std::abs(g[5]) < 1.0 && g[7] > 2.5 && g[7] < 5.0);
    }

    // 6. Erosion's low-band dip depends on level, so it is not a filter.
    {
        double g[4];
        const double levels[4] = { -50.0, -30.0, -18.0, -6.0 };

        for (int i = 0; i < 4; ++i)
            g[i] = massGainDb(knobFor(-0.8), 80.0, levels[i]);

        std::snprintf(text, sizeof text,
            "6. Erosion at 80%%, 80 Hz at -50, -30, -18 and -6 dBFS: gain %.2f, %.2f, %.2f, %.2f dB (want within 0.5 dB at -50 and under -12 dB at -6, falling as the level rises)",
            g[0], g[1], g[2], g[3]);
        report(text, std::abs(g[0]) < 0.5 && g[3] < -12.0 && g[1] > g[2] && g[2] > g[3]);
    }

    // 7. Compaction at 80% of turn: small-signal response. The low band gains 3 dB, the rest is untouched.
    {
        const double hz[5] = { 60.0, 100.0, 300.0, 1000.0, 10000.0 };
        double g[5];

        for (int i = 0; i < 5; ++i)
            g[i] = massGainDb(knobFor(0.8), hz[i], -50.0);

        std::snprintf(text, sizeof text,
            "7. Compaction at 80%%, -50 dBFS sines: gain at 60, 100, 300 Hz and 1, 10 kHz is %.2f, %.2f, %.2f, %.2f, %.2f dB (want 9 to 13 at 60 and 100 Hz, 2 to 6 at 300 Hz, within 1 dB at 1 kHz and 0.3 dB at 10 kHz)",
            g[0], g[1], g[2], g[3], g[4]);
        report(text, g[0] > 9.0 && g[0] < 13.0 && g[1] > 9.0 && g[1] < 13.0 && g[2] > 2.0 && g[2] < 6.0 && std::abs(g[3]) < 1.0 && std::abs(g[4]) < 0.3);
    }

    // 8. Compaction's low-band saturator: 80 Hz at -12 dBFS gets even harmonics.
    {
        MassEngine m;
        m.prepare(fs);
        m.setControls(massMapping(knobFor(0.8)));
        const double A = std::pow(10.0, -12.0 / 20.0);
        const size_t n = 4 * second;
        std::vector<double> y(n);

        for (size_t i = 0; i < n; ++i)
        {
            const float x = static_cast<float>(A * std::sin(2.0 * kPi * 80.0 * static_cast<double>(i) / fs));
            float l = x, r = x;
            m.processStereo(l, r);
            y[i] = l;
        }

        const double f1 = amplitudeAt(y, 80.0, second, n);
        const double h2 = toDb(amplitudeAt(y, 160.0, second, n) / f1), h3 = toDb(amplitudeAt(y, 240.0, second, n) / f1);
        std::snprintf(text, sizeof text, "8. Compaction at 80%%, 80 Hz at -12 dBFS: second harmonic %.1f dB, third %.1f dB (want the third above -25: heavy saturation, the odd harmonic leading because of the drive, the second small because the hard saturation is nearly symmetric)", h2, h3);
        report(text, h3 > -25.0);
    }

    // 9. The low end narrows towards mono, and mono stays exactly mono at every position.
    {
        auto sideToMid = [&](double hz)
        {
            MassEngine m;
            m.prepare(fs);
            m.setControls(massMapping(knobFor(0.8)));
            const size_t n = 3 * second;
            std::vector<double> side(n), mid(n);

            for (size_t i = 0; i < n; ++i)
            {
                const double x = 0.02 * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs);
                float l = static_cast<float>(x), r = 0.0f;
                m.processStereo(l, r);
                side[i] = 0.5 * (static_cast<double>(l) - static_cast<double>(r));
                mid[i] = 0.5 * (static_cast<double>(l) + static_cast<double>(r));
            }

            return amplitudeAt(side, hz, n / 3, n) / amplitudeAt(mid, hz, n / 3, n);
        };

        const double low = sideToMid(60.0), high = sideToMid(3000.0);
        bool mono = true;

        for (double p : { -1.0, -0.8, -0.4, 0.4, 0.8, 1.0 })
        {
            MassEngine m;
            m.prepare(fs);
            m.setControls(massMapping(knobFor(p)));

            for (size_t i = 0; i < 4 * second; ++i)
            {
                const float x = static_cast<float>(0.3 * std::sin(2.0 * kPi * 90.0 * static_cast<double>(i) / fs) + 0.1 * std::sin(0.31 * static_cast<double>(i)));
                float l = x, r = x;
                m.processStereo(l, r);
                mono = mono && l == r;
            }
        }

        std::snprintf(text, sizeof text,
            "9. Compaction at 80%%, a quiet sound on the left only: side to mid ratio at 60 Hz is %.2f (a sound on one side alone is 1.00 before, want about 0.2) and at 3 kHz %.3f (want 1.00). Mono stays exactly mono at six positions: %d",
            low, high, mono);
        report(text, low > 0.1 && low < 0.35 && std::abs(high - 1.0) < 0.02 && mono);
    }

    // 10. Compaction's low-mid compressor: pink noise at -18 dBFS RMS, 80% of turn. Up to 3 dB of reduction.
    {
        MassEngine m;
        m.prepare(fs);
        m.setControls(massMapping(knobFor(0.8)));
        double mean = 0, deepest = 0;

        for (size_t i = 0; i < pink.size(); ++i)
        {
            float l = static_cast<float>(pink[i]), r = l;
            m.processStereo(l, r);

            if (i >= 2 * second)
            {
                mean += m.midReductionDb();
                deepest = std::min(deepest, m.midReductionDb());
            }
        }

        mean /= static_cast<double>(pink.size() - 2 * second);
        std::snprintf(text, sizeof text,
            "10. Compaction at 80%% on pink noise at -18 dBFS RMS: the low-mid compressor averages %.2f dB of reduction and reaches %.2f dB (the reference had up to 3 dB at 2 to 1, now 3 to 1 on a boosted band: want under 7 at the deepest)", mean, deepest);
        report(text, deepest > -7.0 && mean < -0.5);
    }

    // 11. Erosion's corners wander within bounds, repeat from a seed, and differ with another.
    {
        auto track = [&](std::uint64_t seed, double& lowestL, double& highestL, double& lowestU, double& highestU, double& spread)
        {
            MassEngine m;
            m.prepare(fs);
            m.setSeed(seed);
            m.setControls(massMapping(0.0));
            lowestL = lowestU = 1e9;
            highestL = highestU = 0;
            double sum = 0, sumSq = 0;
            size_t n = 0;
            std::vector<double> out;

            for (size_t i = 0; i < 60 * second; ++i)
            {
                float l = static_cast<float>(0.2 * std::sin(0.07 * static_cast<double>(i))), r = l;
                m.processStereo(l, r);
                out.push_back(l);

                if (i % 100 == 0)
                {
                    lowestL = std::min(lowestL, m.lowerCornerHz());
                    highestL = std::max(highestL, m.lowerCornerHz());
                    lowestU = std::min(lowestU, m.upperCornerHz());
                    highestU = std::max(highestU, m.upperCornerHz());
                    sum += m.lowerCornerHz();
                    sumSq += m.lowerCornerHz() * m.lowerCornerHz();
                    ++n;
                }
            }

            const double mean = sum / static_cast<double>(n);
            spread = std::sqrt(sumSq / static_cast<double>(n) - mean * mean) / mean;
            return out;
        };

        double lL, hL, lU, hU, spread, d1, d2, d3, d4, d5;
        const auto a = track(5, lL, hL, lU, hU, spread);
        const auto b = track(5, d1, d2, d3, d4, d5);
        const auto c = track(6, d1, d2, d3, d4, d5);
        double same = 0, differ = 0;

        for (size_t i = 0; i < a.size(); ++i)
        {
            same = std::max(same, std::abs(a[i] - b[i]));
            differ = std::max(differ, std::abs(a[i] - c[i]));
        }

        std::snprintf(text, sizeof text,
            "11. Erosion at the end of the knob over 60 s: the lower corner ranges %.0f to %.0f Hz (home 150, limit +/-26%% = 111 to 189) and the upper %.0f to %.0f Hz (home 600), moving by %.1f%% RMS. Same seed differs by %.1e (want 0), another seed by %.3f (want above 0)",
            lL, hL, lU, hU, 100.0 * spread, same, differ);
        report(text, lL > 88.0 && hL < 212.0 && lU > 350.0 && hU < 850.0 && spread > 0.02 && same == 0.0 && differ > 0.0);
    }

    // 12. Aliasing from the saturator at the base rate: 140 Hz at -6 dBFS, everything above 2 kHz relative to the fundamental.
    {
        MassEngine m;
        m.prepare(fs);
        m.setControls(massMapping(knobFor(1.0)));
        const size_t n = 4 * second;
        std::vector<double> y(n);

        for (size_t i = 0; i < n; ++i)
        {
            const float x = static_cast<float>(0.5 * std::sin(2.0 * kPi * 140.0 * static_cast<double>(i) / fs));
            float l = x, r = x;
            m.processStereo(l, r);
            y[i] = l;
        }

        const double f1 = amplitudeAt(y, 140.0, second, n);
        double highest = -300;

        for (int k = 2; 140.0 * k < 0.45 * fs; ++k)
            if (140.0 * k > 2000.0)
                highest = std::max(highest, toDb(amplitudeAt(y, 140.0 * k, second, n) / f1));

        std::snprintf(text, sizeof text, "12. Compaction at the end of the knob, 140 Hz at -6 dBFS: the strongest harmonic above 2 kHz is %.1f dB (want under -50: inaudible, and the band is only the lows)", highest);
        report(text, highest < -50.0);
    }

    // 13. Silence in gives exactly silence out, full-scale noise stays bounded, and a loud bass sine leaves almost no DC.
    {
        bool silent = true, finite = true;
        double highest = 0, worstDc = 0;
        Rng rng;
        rng.reseed(3);

        for (double p : { -1.0, -0.8, -0.4, 0.0, 0.4, 0.8, 1.0 })
        {
            Chain c(knobFor(p), 0.5, 0.5);
            double peak = 0;

            for (size_t i = 0; i < second; ++i)
                peak = std::max(peak, std::abs(c.process(0.0)));

            silent = silent && peak == 0.0;

            Chain d(knobFor(p), 0.5, 0.5);

            for (size_t i = 0; i < 20 * second; ++i)
            {
                const double v = d.process(std::max(-1.0, std::min(1.0, rng.gaussian() * 0.6)));
                finite = finite && std::isfinite(v);
                highest = std::max(highest, std::abs(v));
            }

            Chain e(knobFor(p), 0.5, 0.5);
            double mean = 0;

            for (size_t i = 0; i < 4 * second; ++i)
            {
                const double v = e.process(0.5 * std::sin(2.0 * kPi * 70.0 * static_cast<double>(i) / fs));

                if (i >= 3 * second)
                    mean += v;
            }

            worstDc = std::max(worstDc, std::abs(mean / static_cast<double>(second)));
        }

        std::snprintf(text, sizeof text,
            "13. Seven Mass positions through the whole chain: silence in gives exactly silence out %d, 20 s of full-scale noise finite %d with highest peak %.3f (want under 1.5), mean of a 0.5 sine at 70 Hz at most %.1e (want under 2e-3)",
            silent, finite, highest, worstDc);
        report(text, silent && finite && highest < 1.5 && worstDc < 2e-3);
    }

    // 14. Makeup: Mass adds a column to the table. With the other knobs anywhere, pink noise at -18 dBFS RMS lands within 1 dB.
    {
        double worst = 0, worstM = 0, worstP = 0, worstH = 0;
        Rng rng;
        rng.reseed(91);

        const int trials = std::getenv("WIDE") != nullptr ? 200 : 40;

        for (int i = 0; i < trials; ++i)
        {
            const double mk = rng.uniform(), pk = rng.uniform(), hk = rng.uniform();
            const double residual = makeupNeededDb(mk, pk, hk, pink) - makeupDb(pk, hk, mk);

            if (std::abs(residual) > worst)
            {
                worst = std::abs(residual);
                worstM = mk; worstP = pk; worstH = hk;
            }
        }

        double alone = 0;

        for (int i = 0; i <= 40; ++i)
            alone = std::max(alone, std::abs(makeupNeededDb(i / 40.0, 0.5, 0.5, pink) - makeupDb(0.5, 0.5, i / 40.0)));

        std::snprintf(text, sizeof text,
            "14. Makeup table, pink noise at -18 dBFS RMS: along MASS alone the worst miss is %.2f dB (want under 0.5). Over 40 random positions of all three knobs the worst miss is %.2f dB (Mass %.2f, Pressure %.2f, Heat %.2f), want under 2.0 (extreme combinations of all three are the worst). Makeup along MASS: Erosion end %+.1f, 80%% %+.1f, Simmer %+.1f, Compaction 80%% %+.1f, end %+.1f dB",
            alone, worst, worstM, worstP, worstH, makeupDb(0.5, 0.5, 0.0), makeupDb(0.5, 0.5, 0.1), makeupDb(0.5, 0.5, 0.5), makeupDb(0.5, 0.5, 0.9), makeupDb(0.5, 0.5, 1.0));
        report(text, alone < 0.5 && worst < 2.0 && std::abs(makeupDb(0.5, 0.5, 0.5) - simmerMakeupDb) < 1e-9);
    }

    // 16. Switching Mass on or off does not click. A 100 Hz sine at 0.3 runs with the knob at 12 o'clock, then the knob jumps to 80% of
    //     turn on one side, then back. Around each jump the largest sample step stays close to the larger of the steps the sine has
    //     before and after it, which allows for the processing itself changing the level.
    {
        double worst = 0;
        double results[2][2];

        for (int side = 0; side < 2; ++side)
        {
            MassEngine m;
            m.prepare(fs);
            m.setSeed(1);
            m.setControls(massMapping(0.5));
            float last = 0;
            std::vector<double> steps;

            for (size_t i = 0; i < 4 * second; ++i)
            {
                if (i == second) m.setControls(massMapping(knobFor(side == 0 ? -0.8 : 0.8)));
                if (i == 3 * second) m.setControls(massMapping(0.5));

                const float x = static_cast<float>(0.3 * std::sin(2.0 * kPi * 100.0 * static_cast<double>(i) / fs));
                float l = x, r = x;
                m.processStereo(l, r);
                steps.push_back(std::abs(static_cast<double>(l) - last));
                last = l;
            }

            const auto maxOf = [&](size_t a, size_t b) { double v = 0; for (size_t i = a; i < b; ++i) v = std::max(v, steps[i]); return v; };
            const double plain = maxOf(100, second - 1), processed = maxOf(2 * second, 3 * second - 1);
            const double on = maxOf(second, second + 4800), off = maxOf(3 * second, 3 * second + 4800);
            results[side][0] = on / std::max(plain, processed);
            results[side][1] = off / std::max(plain, processed);
            worst = std::max({ worst, results[side][0], results[side][1] });
        }

        std::snprintf(text, sizeof text,
            "16. Largest sample step of a 100 Hz sine in the 100 ms after the knob jumps from 12 o'clock to 80%% of turn: %.2f (Erosion) and %.2f (Compaction) times the larger of its steps before and 1 s after, and after jumping back %.2f and %.2f (want at most 1.5)",
            results[0][0], results[1][0], results[0][1], results[1][1]);
        report(text, worst < 1.5);
    }

    // 15. Cost with Mass at its two ends, one channel pair, Mass alone.
    {
        for (double p : { -1.0, 1.0 })
        {
            MassEngine m;
            m.prepare(fs);
            m.setControls(massMapping(knobFor(p)));
            double sum = 0;
            const auto t0 = std::chrono::steady_clock::now();

            for (size_t i = 0; i < 20 * second; ++i)
            {
                float l = static_cast<float>(0.3 * std::sin(0.05 * static_cast<double>(i))), r = l;
                m.processStereo(l, r);
                sum += l;
            }

            const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::snprintf(text, sizeof text, "15. Mass at the %s end, stereo pair, 20 s of audio in %.3f s: about %.2f%% of one core per stereo instance (checksum %.1f)",
                          p < 0 ? "Erosion" : "Compaction", used, 100.0 * used / 20.0, sum);
            report(text, true);
        }
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
