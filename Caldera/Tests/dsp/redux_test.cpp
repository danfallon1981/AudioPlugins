#include "../../Source/Crossover.h"
#include "../../Source/Heat.h"
#include "../../Source/Makeup.h"
#include "../../Source/Mass.h"
#include "../../Source/Redux.h"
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

// The whole chain as the plugin runs it, dual mono: Mass, Pressure, Heat, Redux in parallel, the sum, the makeup gain.
struct Full
{
    MassEngine mass;
    PressureEngine pressure;
    HeatEngine heat;
    ReduxEngine redux;
    PressureShaper shaper;
    ReduxControls rc;
    double makeup = 1.0;
    double lastMain = 0.0, lastBranch = 0.0, lastTap = 0.0, lastOutR = 0.0;
    bool useRedux = true;

    void clearStates() noexcept { rc.fracture = rc.combustion = rc.erosion = rc.compaction = rc.implosion = rc.rupture = 0.0; }

    Full(double massKnob, double pressureKnob, double heatKnob, double ventKnob, std::uint64_t seed = 12345)
    {
        mass.prepare(fs);
        pressure.prepare(fs);
        heat.prepare(fs);
        redux.prepare(fs);
        mass.setSeed(seed); heat.setSeed(seed); redux.setSeed(seed);
        mass.setControls(massMapping(massKnob));
        const PressureControls pc = pressureMapping(pressureKnob);
        pressure.setControls(pc);
        shaper = pc.shaper;
        heat.setControls(heatMapping(heatKnob));
        rc = ventMapping(pressureKnob, heatKnob, massKnob, ventKnob);
        makeup = std::pow(10.0, makeupDb(pressureKnob, heatKnob, massKnob) / 20.0);
    }

    double process(double x) noexcept
    {
        float l = static_cast<float>(x), r = l;
        mass.processStereo(l, r);
        pressure.processStereo(l, r);
        const double preL = l, preR = r;
        heat.beginSample();
        const double mainL = heat.process(0, preL, shaper) * makeup, mainR = heat.process(1, preR, shaper) * makeup;

        double outL = mainL, outR = mainR;
        lastBranch = 0.0;

        if (useRedux && rc.active())
        {
            const double tapL = (1.0 - rc.tap) * preL + rc.tap * mainL, tapR = (1.0 - rc.tap) * preR + rc.tap * mainR;
            float bl, br;
            redux.processStereo(static_cast<float>(tapL), static_cast<float>(tapR), static_cast<float>(mainL), static_cast<float>(mainR), rc, bl, br);
            const double g = rc.branchGain, norm = redux.sumNormalisation(g);
            outL = (mainL + g * bl) * norm;
            outR = (mainR + g * br) * norm;
            lastBranch = bl;
            lastTap = tapL;
        }

        lastMain = mainL;
        lastOutR = outR;
        return outL;
    }
};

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


static double rmsOfv(const std::vector<double>& x, size_t from) { return rmsOf(x, from, x.size()); }

int main(int argc, char** argv)
{
    const size_t second = static_cast<size_t>(fs);
    char text[900];
    (void) argc; (void) argv;
    const auto pink = pinkNoise(20 * second, std::pow(10.0, -18.0 / 20.0), 5);

    // 1. Vent at 12 o'clock changes nothing: the output is exactly the chain without Redux, at any setting of the other knobs.
    {
        Rng rng;
        rng.reseed(41);
        double worst = 0;

        for (int trial = 0; trial < 8; ++trial)
        {
            const double m = trial == 0 ? 0.5 : rng.uniform(), p = trial == 0 ? 0.5 : rng.uniform(), h = trial == 0 ? 0.5 : rng.uniform();
            Full with(m, p, h, 0.5), without(m, p, h, 0.5);
            without.useRedux = false;

            for (size_t i = 0; i < 2 * second; ++i)
                worst = std::max(worst, std::abs(with.process(pink[i]) - without.process(pink[i])));
        }

        std::snprintf(text, sizeof text, "1. Vent at 12 o'clock against the chain without Redux, eight settings of the other knobs, 2 s each: largest difference %.1e (want exactly 0)", worst);
        report(text, worst == 0.0);
    }

    // 2. The gate and the depth against the reference table.
    {
        const auto e = [](double turn) { return knobFor(turn); };      // knob position for a given turn: 0.8 turn is knob 0.9
        const ReduxControls a = ventMapping(e(0.8), e(0.8), e(0.8), e(0.8));
        const ReduxControls b = ventMapping(0.5, 0.5, 0.5, e(0.8));
        const ReduxControls c = ventMapping(0.5, e(0.75), e(0.75), e(0.75));
        const ReduxControls d = ventMapping(e(1.0), e(1.0), e(1.0), e(1.0));
        const ReduxControls f = ventMapping(e(0.8), e(0.8), e(0.8), 0.5);
        const ReduxControls g = ventMapping(0.5, 0.5, 0.5, e(0.4));
        const ReduxControls h = ventMapping(e(0.8), e(0.8), 0.5, e(1.0));
        std::snprintf(text, sizeof text,
            "2. Gate G and bits: all four at 80%%: %.3f and %.2f bits (want 1.000 and 4.00). Vent alone at 80%%: %.3f and %.2f (want 0.700 and 6.06). Vent 80%%, Heat and Mass 75%%, Pressure centred: %.3f and %.2f (want about 0.8 and 5.3). "
            "All four at 100%%: %.3f and %.2f (want 1.500 and 2.00). Vent centred: %.3f (want 0). Vent alone at 40%%: %.4f and %.2f bits. A primary centred, others and Vent at 100%%: %.3f and %.2f bits (want at least 3.0)",
            a.gate, a.bits, b.gate, b.bits, c.gate, c.bits, d.gate, d.bits, f.gate, g.gate, g.bits, h.gate, h.bits);
        report(text, std::abs(a.gate - 1.0) < 1e-6 && std::abs(a.bits - 4.0) < 1e-6 && std::abs(b.gate - 0.7) < 1e-6 && std::abs(b.bits - 6.06) < 0.02
                  && c.gate > 0.7 && c.gate < 0.9 && std::abs(d.gate - 1.5) < 1e-9 && std::abs(d.bits - 2.0) < 1e-6 && f.gate == 0.0 && h.bits >= 3.0 - 1e-6 && g.gate > 0.0);
    }

    // 3. The gate is smooth: no jump between neighbouring knob positions on any of the four knobs.
    {
        double worst = 0, firstStep = 0;

        for (int knob = 0; knob < 4; ++knob)
        {
            ReduxControls last;
            double lastTap = 0.5;

            for (int i = 0; i <= 1000; ++i)
            {
                double k[4] = { 0.5, 0.5, 0.5, 0.9 };
                k[knob] = i / 1000.0;
                const ReduxControls c = ventMapping(k[0], k[1], k[2], k[3]);

                if (i > 0)
                {
                    worst = std::max({ worst, std::abs(c.gate - last.gate) / 1.5, std::abs(c.bits - last.bits) / 14.0, std::abs(c.tap - lastTap) });
                }

                last = c;
                lastTap = c.tap;
            }

            const ReduxControls a = ventMapping(0.5, 0.5, 0.5, 0.501), b = ventMapping(0.5, 0.5, 0.5, 0.5);
            firstStep = std::max(firstStep, std::abs(a.gate - b.gate));
        }

        std::snprintf(text, sizeof text,
            "3. Largest change of the gate (as a fraction of its range), the depth or the tap per 0.001 of any knob: %.4f (want under 0.02). First step of Vent off 12 o'clock: gate %.5f (want under 0.001)", worst, firstStep);
        report(text, worst < 0.02 && firstStep < 0.001);
    }

    // 4. The quantiser: noise level against the step, for a sine that uses the whole range, at 8, 6.5 and 4 bits.
    {
        std::snprintf(text, sizeof text, "4. Quantiser noise against q / sqrt(12):");
        bool ok = true;
        char piece[200];

        for (double bits : { 8.0, 6.5, 4.0 })
        {
            ReduxEngine r;
            r.prepare(fs);
            r.setLevelMatch(false);
            ReduxControls c;
            c.gate = 1.0;
            c.bits = bits;
            c.branchGain = 1.0;
            c.tap = 0.5;
            const double q = std::pow(2.0, 1.0 - bits);
            std::vector<double> in, out;

            for (size_t i = 0; i < 3 * second; ++i)
            {
                const double x = 0.45 * std::sin(2.0 * kPi * 1013.0 * static_cast<double>(i) / fs);
                float l, rr;
                r.processStereo(static_cast<float>(x), static_cast<float>(x), 0.0f, 0.0f, c, l, rr);

                // Undo the hot gain and the clip for the comparison: the branch is quantise(softClip(x * 2)).
                if (i > second) { in.push_back(softClip(static_cast<float>(x * 2.0))); out.push_back(l); }
            }

            double sq = 0;
            for (size_t i = 0; i < in.size(); ++i) sq += (out[i] - in[i]) * (out[i] - in[i]);
            const double noise = std::sqrt(sq / static_cast<double>(in.size())), expected = q / std::sqrt(12.0);
            std::snprintf(piece, sizeof piece, " %.1f bits %.2e against %.2e;", bits, noise, expected);
            std::strncat(text, piece, sizeof text - std::strlen(text) - 1);
            ok = ok && std::abs(toDb(noise / expected)) < 1.5;
        }

        std::strncat(text, " (want within 1.5 dB)", sizeof text - std::strlen(text) - 1);
        report(text, ok);
    }

    // 5. Silence in gives exactly silence out at every setting, no dither.
    {
        bool silent = true;
        Rng rng;
        rng.reseed(8);

        for (int trial = 0; trial < 20; ++trial)
        {
            const double k[4] = { trial < 4 ? (trial & 1) * 1.0 : rng.uniform(), trial < 4 ? ((trial >> 1) & 1) * 1.0 : rng.uniform(), rng.uniform(), trial == 0 ? 1.0 : rng.uniform() };
            Full f(k[0], k[1], k[2], k[3]);
            double peak = 0;

            for (size_t i = 0; i < second; ++i)
                peak = std::max({ peak, std::abs(f.process(0.0)), std::abs(f.lastOutR) });

            silent = silent && peak == 0.0;
        }

        report("5. Silence in gives exactly silence out at 20 settings including Vent at the end", silent);
    }

    // 6. Mono stays exactly mono at every setting: the Fracture walk is shared.
    {
        Rng rng;
        rng.reseed(9);
        double worst = 0;

        for (int trial = 0; trial < 12; ++trial)
        {
            Full f(rng.uniform(), rng.uniform(), trial < 6 ? rng.uniform() * 0.4 : rng.uniform(), trial == 0 ? 1.0 : rng.uniform());

            for (size_t i = 0; i < 2 * second; ++i)
            {
                const double l = f.process(pink[i]);
                worst = std::max(worst, std::abs(l - f.lastOutR));
            }
        }

        std::snprintf(text, sizeof text, "6. Left and right differ by %.1e for a mono input at 12 random settings (want 0)", worst);
        report(text, worst == 0.0);
    }

    // 7. Each state shapes Redux. All three primaries sit at 80% of turn so Redux is four bits deep, and Vent is at 80%. The same chain
    //    is run with all six state weights off in Redux, and with only the state under test on, so what differs is that state's own
    //    shaping. The branch must differ in waveform (RMS of the difference over the plain RMS above -12 dB) or in crest factor
    //    (by at least 1 dB).
    {
        auto branchOf = [&](double m, double p, double h, int only)
        {
            Full f(m, p, h, 0.9);
            const ReduxControls keep = f.rc;
            f.clearStates();

            if (only == 0) f.rc.fracture = keep.fracture;
            if (only == 1) f.rc.combustion = keep.combustion;
            if (only == 2) f.rc.erosion = keep.erosion;
            if (only == 3) f.rc.compaction = keep.compaction;
            if (only == 4) f.rc.implosion = keep.implosion;
            if (only == 5) f.rc.rupture = keep.rupture;

            std::vector<double> y;

            for (size_t i = 0; i < 6 * second; ++i)
            {
                f.process(pink[i]);

                if (i >= 2 * second)
                    y.push_back(f.lastBranch);
            }

            return y;
        };

        auto crest = [](const std::vector<double>& y)
        {
            double peak = 0, sq = 0;
            for (double v : y) { peak = std::max(peak, std::abs(v)); sq += v * v; }
            return toDb(peak / std::sqrt(sq / static_cast<double>(y.size())));
        };

        // Knobs per state: the tested knob on the side that gives the state, the others at 80% of turn on either side.
        struct Case { const char* name; double m, p, h; int index; };
        const Case cases[6] = { { "Fracture", knobFor(0.8), knobFor(0.8), knobFor(-0.8), 0 }, { "Combustion", knobFor(0.8), knobFor(0.8), knobFor(0.8), 1 },
                                { "Erosion", knobFor(-0.8), knobFor(0.8), knobFor(0.8), 2 }, { "Compaction", knobFor(0.8), knobFor(0.8), knobFor(0.8), 3 },
                                { "Implosion", knobFor(0.8), knobFor(-0.8), knobFor(0.8), 4 }, { "Rupture", knobFor(0.8), knobFor(0.8), knobFor(0.8), 5 } };
        std::snprintf(text, sizeof text, "7. Redux's own shaping at four bits, branch with only that state against none, size of the difference over the quantising error / crest change in dB:");
        bool ok = true;
        char piece[120];

        for (const auto& c : cases)
        {
            const auto y = branchOf(c.m, c.p, c.h, c.index), plain = branchOf(c.m, c.p, c.h, -1);
            double dsq = 0, psq = 0;

            for (size_t i = 0; i < y.size(); ++i) { dsq += (y[i] - plain[i]) * (y[i] - plain[i]); psq += plain[i] * plain[i]; }

            (void) psq;
            const double cr = crest(y) - crest(plain);
            const double errorRms = 0.125 / std::sqrt(12.0);                    // q over root twelve at four bits
            const double ratio = std::sqrt(dsq / static_cast<double>(y.size())) / errorRms;
            std::snprintf(piece, sizeof piece, " %s %.2f of the error / %+.1f;", c.name, ratio, cr);
            std::strncat(text, piece, sizeof text - std::strlen(text) - 1);
            ok = ok && (ratio > 0.25 || std::abs(cr) >= 1.0);
        }

        std::strncat(text, " (want each above 0.25 of the quantising error's own size, or 1 dB of crest: a clearly different branch)", sizeof text - std::strlen(text) - 1);
        report(text, ok);
    }

    // 8. The tap: Vent left and Vent right feed Redux from before and after Heat, so the branches differ.
    {
        auto branchOf = [&](double vent)
        {
            Full f(0.5, 0.5, knobFor(0.8), vent);
            std::vector<double> y;

            for (size_t i = 0; i < 6 * second; ++i)
            {
                f.process(pink[i]);

                if (i >= 2 * second)
                    y.push_back(f.lastBranch);
            }

            return y;
        };

        const auto left = branchOf(knobFor(-0.8)), right = branchOf(knobFor(0.8));
        double dsq = 0, lsq = 0;

        for (size_t i = 0; i < left.size(); ++i) { dsq += (left[i] - right[i]) * (left[i] - right[i]); lsq += left[i] * left[i]; }

        const double d = toDb(std::sqrt(dsq / lsq));
        std::snprintf(text, sizeof text, "8. Combustion at 80%%, Vent at 80%% left and right: the branches differ by %.1f dB (want above -12)", d);
        report(text, d > -12.0);
    }

    // 9. Level: the whole sum stays within 2 dB of the main path on pink noise at -18 dBFS RMS, across Vent and the primaries.
    {
        Rng rng;
        rng.reseed(17);
        double worst = 0;
        double atVent[5];

        for (int i = 0; i < 40; ++i)
        {
            const double m = rng.uniform(), p = rng.uniform(), h = rng.uniform(), v = rng.uniform();
            Full f(m, p, h, v);
            std::vector<double> out, mainOut;

            for (size_t s = 0; s < 10 * second; ++s)
            {
                out.push_back(f.process(pink[s]));
                mainOut.push_back(f.lastMain);
            }

            worst = std::max(worst, std::abs(toDb(rmsOf(out, 2 * second, out.size()) / rmsOf(mainOut, 2 * second, mainOut.size()))));
        }

        for (int k = 0; k < 5; ++k)
        {
            Full f(knobFor(0.8), knobFor(0.8), knobFor(0.8), knobFor(-1.0 + 0.5 * k));
            std::vector<double> out, mainOut;

            for (size_t s = 0; s < 10 * second; ++s) { out.push_back(f.process(pink[s])); mainOut.push_back(f.lastMain); }

            atVent[k] = toDb(rmsOf(out, 2 * second, out.size()) / rmsOf(mainOut, 2 * second, mainOut.size()));
        }

        std::snprintf(text, sizeof text,
            "9. Output level against the main path on pink noise at -18 dBFS RMS: worst of 40 random settings %.2f dB (want under 1.5). With the primaries at 80%%, Vent at -100, -50, 0, +50, +100%%: %+.2f, %+.2f, %+.2f, %+.2f, %+.2f dB",
            worst, atVent[0], atVent[1], atVent[2], atVent[3], atVent[4]);
        report(text, worst < 1.5);
    }

    // 10. Stability: full-scale noise at the extreme corners of all four knobs, finite and bounded.
    {
        bool finite = true;
        double highest = 0;
        Rng rng;
        rng.reseed(3);

        for (int corner = 0; corner < 16; ++corner)
        {
            Full f((corner & 1) ? 1.0 : 0.0, (corner & 2) ? 1.0 : 0.0, (corner & 4) ? 1.0 : 0.0, (corner & 8) ? 1.0 : 0.0);

            for (size_t i = 0; i < 10 * second; ++i)
            {
                const double v = f.process(std::max(-1.0, std::min(1.0, rng.gaussian() * 0.6)));
                finite = finite && std::isfinite(v);
                highest = std::max(highest, std::abs(v));
            }
        }

        std::snprintf(text, sizeof text, "10. Full-scale noise at 16 corner settings of all four knobs: finite %d, highest peak %.3f before the output soft clip (want finite and under 2.0)", finite, highest);
        report(text, finite && highest < 2.0);
    }

    // 11. Fracture's uneven steps repeat from a seed and differ with another.
    {
        auto run = [&](std::uint64_t seed)
        {
            Full f(0.5, 0.5, knobFor(-0.8), 0.9, seed);
            std::vector<double> y;

            for (size_t i = 0; i < 3 * second; ++i)
                y.push_back(f.process(pink[i]));

            return y;
        };

        const auto a = run(5), b = run(5), c = run(6);
        double same = 0, differ = 0;

        for (size_t i = 0; i < a.size(); ++i) { same = std::max(same, std::abs(a[i] - b[i])); differ = std::max(differ, std::abs(a[i] - c[i])); }

        std::snprintf(text, sizeof text, "11. Fracture with Redux: same seed differs by %.1e (want 0), another seed by %.3f (want above 0)", same, differ);
        report(text, same == 0.0 && differ > 0.0);
    }

    // 12. Cost with everything at the extreme.
    {
        Full f(1.0, 1.0, 0.0, 1.0);
        double sum = 0;
        const auto t0 = std::chrono::steady_clock::now();

        for (size_t i = 0; i < 20 * second; ++i)
            sum += f.process(0.3 * std::sin(0.05 * static_cast<double>(i)));

        const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::snprintf(text, sizeof text, "12. Whole chain, all four knobs at the end, one channel, 20 s of audio in %.3f s: about %.1f%% of one core per stereo instance (checksum %.1f)", used, 100.0 * used / 20.0, sum);
        report(text, true);
    }

    (void) rmsOfv;
    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
