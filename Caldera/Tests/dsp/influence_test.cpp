// The influence matrix: the twelve strengths (Influence.h) and the twelve hooks, four each into Mass, Heat and Pressure.

#include "../../Source/Heat.h"
#include "../../Source/Influence.h"
#include "../../Source/Makeup.h"
#include "../../Source/Mass.h"
#include "../../Source/OrganicMod.h"
#include "../../Source/Pressure.h"

#include <chrono>
#include <cstdio>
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

static double meanOf(const std::vector<double>& x, size_t from, size_t to)
{
    double s = 0;

    for (size_t i = from; i < to; ++i)
        s += x[i];

    return s / static_cast<double>(to - from);
}

static double peakOf(const std::vector<double>& x, size_t from, size_t to)
{
    double m = 0;

    for (size_t i = from; i < to; ++i)
        m = std::max(m, std::abs(x[i]));

    return m;
}

//==============================================================================
// Mass alone, with hook strengths. The input is dual mono unless a right channel is given.
struct Result
{
    std::vector<double> l, r;
};

static Result runMass(double massKnob, const MassInfluences& hooks, const std::vector<double>& inL, const std::vector<double>& inR = {},
                      std::uint64_t seed = 1, bool setHooks = true)
{
    MassEngine m;
    m.prepare(fs);
    m.setSeed(seed);
    m.setControls(massMapping(massKnob));

    if (setHooks)
        m.setInfluences(hooks);

    Result out;
    out.l.resize(inL.size());
    out.r.resize(inL.size());

    for (size_t i = 0; i < inL.size(); ++i)
    {
        float l = static_cast<float>(inL[i]);
        float r = static_cast<float>(inR.empty() ? inL[i] : inR[i]);
        m.processStereo(l, r);
        out.l[i] = l;
        out.r[i] = r;
    }

    return out;
}

static std::vector<double> sine(double hz, double level, size_t n)
{
    std::vector<double> x(n);

    for (size_t i = 0; i < n; ++i)
        x[i] = level * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs);

    return x;
}

static std::vector<double> noise(size_t n, double level, std::uint64_t seed)
{
    Rng rng;
    rng.reseed(seed);
    std::vector<double> x(n);

    for (auto& v : x)
        v = std::max(-1.0, std::min(1.0, level * rng.gaussian()));

    return x;
}

static MassInfluences only(int hook, double strength)
{
    MassInfluences h;

    if (hook == 1) h.jitter = strength;
    if (hook == 2) h.halo = strength;
    if (hook == 11) h.pinch = strength;
    if (hook == 12) h.tear = strength;

    return h;
}

int main()
{
    const size_t second = static_cast<size_t>(fs);
    char text[1200];

    // 1. Strength worked examples.
    {
        const double heat80 = knobFor(-0.8), massA = knobFor(-0.8), ventC = 0.5, ventL = knobFor(-0.8), ventR = knobFor(0.8);
        const InfluenceStrengths c = computeInfluences(heat80, massA, 0.5, ventC);
        const InfluenceStrengths l = computeInfluences(heat80, massA, 0.5, ventL);
        const InfluenceStrengths r = computeInfluences(heat80, massA, 0.5, ventR);

        // Fracture (80% left) into Mass (80% left): 0.8 x 1 x vent scale x side weight x gate 1.
        std::snprintf(text, sizeof text,
            "1. Hook 1 (Fracture to Mass) with both knobs at 80%% left: Vent centred %.3f, Vent 80%% left %.3f, Vent 80%% right %.3f (want 0.200, 1.120, 0.480)",
            c[1], l[1], r[1]);
        report(text, std::abs(c[1] - 0.2) < 1e-6 && std::abs(l[1] - 1.12) < 1e-6 && std::abs(r[1] - 0.48) < 1e-6);
    }

    // 2. Exactly 0 where it should be, for all twelve: source at 12 o'clock, source on the wrong side, target at 12 o'clock.
    {
        const double grid[] = { 0.0, 0.1, 0.3, 0.45, 0.5, 0.55, 0.7, 0.9, 1.0 };
        size_t checked = 0;
        bool ok = true;

        for (double h : grid) for (double m : grid) for (double p : grid) for (double v : grid)
        {
            const InfluenceStrengths s = computeInfluences(h, m, p, v);
            const double knobs[3] = { h, m, p };

            for (size_t i = 0; i < 12; ++i)
            {
                const HookDefinition& d = influenceHooks[i];
                const double source = knobs[static_cast<int>(d.source)], target = knobs[static_cast<int>(d.target)];
                const bool expectZero = source == 0.5 || (d.negativeState ? source > 0.5 : source < 0.5) || target == 0.5;

                ++checked;

                if (expectZero && s.hook[i] != 0.0)
                    ok = false;

                if (! expectZero && ! (s.hook[i] > 0.0))
                    ok = false;
            }
        }

        std::snprintf(text, sizeof text, "2. Source at 12 o'clock, source on the wrong side and target at 12 o'clock all give exactly 0, and every other case is above 0: %zu cases over the 12 hooks", checked);
        report(text, ok);
    }

    // 3. Vent scale and side weights.
    {
        const double s0 = ventScale(0.5), s80 = ventScale(knobFor(0.8)), s100 = ventScale(1.0);
        const double wNeg0 = ventSideWeight(0.5, true), wPosOnLeft = ventSideWeight(knobFor(-0.8), false), wNegOnLeft = ventSideWeight(knobFor(-0.8), true);
        const double wNegOnRight = ventSideWeight(knobFor(0.8), true), wPosOnRight = ventSideWeight(knobFor(0.8), false);
        std::snprintf(text, sizeof text,
            "3. Vent scale %.3f, %.3f and %.3f at 12 o'clock, 80%% and 100%% (want 0.250, 1.000, 1.518). Side weight with Vent centred %.2f, matching at 80%% %.2f and %.2f, opposing at 80%% %.2f and %.2f (want 1, 1.4, 1.4, 0.6, 0.6). Lowest weight over the whole knob %.3f (floor 0.2)",
            s0, s80, s100, wNeg0, wNegOnLeft, wPosOnRight, wPosOnLeft, wNegOnRight, [] { double lo = 9; for (int i = 0; i <= 1000; ++i) { lo = std::min(lo, ventSideWeight(i / 1000.0, true)); lo = std::min(lo, ventSideWeight(i / 1000.0, false)); } return lo; }());
        report(text, std::abs(s0 - 0.25) < 1e-9 && std::abs(s80 - 1.0) < 1e-9 && std::abs(s100 - (0.25 + 0.75 * 1.69)) < 1e-9
                  && wNeg0 == 1.0 && std::abs(wNegOnLeft - 1.4) < 1e-9 && std::abs(wPosOnRight - 1.4) < 1e-9
                  && std::abs(wPosOnLeft - 0.6) < 1e-9 && std::abs(wNegOnRight - 0.6) < 1e-9);
    }

    // 4. No chains: a hook depends on its source, its target and Vent only.
    {
        const double grid[] = { 0.0, 0.1, 0.3, 0.5, 0.7, 0.9, 1.0 };
        bool ok = true;

        for (double a : grid) for (double b : grid) for (double v : grid) for (double other : grid)
        {
            for (size_t i = 0; i < 12; ++i)
            {
                const HookDefinition& d = influenceHooks[i];

                // Which primary does this hook not use? Compute with a baseline third knob of 0.5 and with `other`.
                double k0[3] = { a, b, 0.5 }, k1[3] = { a, b, other };

                const int third = 3 - static_cast<int>(d.source) - static_cast<int>(d.target);
                double x[3] = { a, b, 0.5 };

                // Put a and b on the two used primaries and the varying value on the unused one.
                double used0 = a, used1 = b;
                double base[3], varied[3];
                base[static_cast<int>(d.source)] = used0; base[static_cast<int>(d.target)] = used1; base[third] = 0.5;
                varied[static_cast<int>(d.source)] = used0; varied[static_cast<int>(d.target)] = used1; varied[third] = other;
                (void) k0; (void) k1; (void) x;

                const double s0 = computeInfluences(base[0], base[1], base[2], v).hook[i];
                const double s1 = computeInfluences(varied[0], varied[1], varied[2], v).hook[i];

                if (s0 != s1)
                    ok = false;
            }
        }

        report("4. No chains: each of the twelve strengths is unchanged when the primary it does not use moves", ok);
    }

    // 5. Limit.
    {
        double highest = 0;

        for (int a = 0; a <= 20; ++a) for (int b = 0; b <= 20; ++b) for (int c = 0; c <= 20; ++c) for (int v = 0; v <= 20; ++v)
        {
            const InfluenceStrengths s = computeInfluences(a / 20.0, b / 20.0, c / 20.0, v / 20.0);

            for (double x : s.hook)
                highest = std::max(highest, x);
        }

        std::snprintf(text, sizeof text, "5. Highest strength over 194481 knob combinations: %.4f (want 1.5, the limit)", highest);
        report(text, std::abs(highest - 1.5) < 1e-12);
    }

    // 6. Smooth: no strength steps as a knob moves.
    {
        double worst = 0;
        Rng rng;
        rng.reseed(77);

        for (int trial = 0; trial < 400; ++trial)
        {
            double k[4] = { std::abs(rng.gaussian()) * 0.4, std::abs(rng.gaussian()) * 0.4, std::abs(rng.gaussian()) * 0.4, std::abs(rng.gaussian()) * 0.4 };

            for (auto& v : k)
                v = std::fmod(v, 1.0);

            const int moving = trial % 4;

            k[moving] = 0.0;
            InfluenceStrengths last = computeInfluences(k[0], k[1], k[2], k[3]);

            for (int i = 1; i <= 1000; ++i)
            {
                k[moving] = i / 1000.0;
                const InfluenceStrengths s = computeInfluences(k[0], k[1], k[2], k[3]);

                for (size_t h = 0; h < 12; ++h)
                    worst = std::max(worst, std::abs(s.hook[h] - last.hook[h]));

                last = s;
            }
        }

        std::snprintf(text, sizeof text, "6. Largest change in any strength per 0.001 of knob over 400 sweeps: %.4f (limit 0.02; strengths run 0 to 1.5)", worst);
        report(text, worst < 0.02);
    }

    const size_t n = 12 * second;
    const auto bass = sine(80.0, std::pow(10.0, -12.0 / 20.0), n);

    // 7. Strength 0 is exactly nothing, and a hook that ends returns to exactly 0.
    {
        const double knobs[] = { knobFor(-0.8), knobFor(-0.3), knobFor(0.3), knobFor(0.8), knobFor(1.0) };
        double worst = 0;
        const auto in = noise(6 * second, 0.2, 5);

        for (double k : knobs)
        {
            const Result a = runMass(k, MassInfluences {}, in, {}, 3, false);
            const Result b = runMass(k, MassInfluences {}, in, {}, 3, true);

            for (size_t i = 0; i < in.size(); ++i)
                worst = std::max({ worst, std::abs(a.l[i] - b.l[i]), std::abs(a.r[i] - b.r[i]) });
        }

        // A hook switched on and off again settles to exactly 0 inside a second.
        MassEngine m;
        m.prepare(fs);
        m.setControls(massMapping(knobFor(0.5)));
        m.setInfluences({ 1.0, 1.0, 1.0, 1.0 });

        for (int i = 0; i < static_cast<int>(second); ++i) { float l = 0.1f, r = 0.1f; m.processStereo(l, r); }

        m.setInfluences({});

        for (int i = 0; i < static_cast<int>(second); ++i) { float l = 0.1f, r = 0.1f; m.processStereo(l, r); }

        const MassInfluences& s = m.smoothedInfluences();
        std::snprintf(text, sizeof text,
            "7. Strength 0 against never setting a hook, five Mass settings, 6 s of noise: largest difference %.1e (want exactly 0). After a second at 1 and a second back at 0 the smoothed strengths are %.1e, %.1e, %.1e, %.1e (want exactly 0)",
            worst, s.jitter, s.halo, s.pinch, s.tear);
        report(text, worst == 0.0 && s.jitter == 0.0 && s.halo == 0.0 && s.pinch == 0.0 && s.tear == 0.0);
    }

    // 8. Hook 1, Fracture to Mass: the corners and the low band's phase rotation jitter on their own walks.
    {
        struct Stats { double lowMax, lowRms, highMax, highRms; };

        const auto corners = [&](double massKnob, double strength, std::uint64_t seed, std::vector<double>* lowerTrace = nullptr, std::vector<double>* walkTrace = nullptr)
        {
            MassEngine m;
            m.prepare(fs);
            m.setSeed(seed);
            m.setControls(massMapping(massKnob));
            m.setInfluences(only(1, strength));
            Stats s { 0, 0, 0, 0 };
            double sumLow = 0, sumHigh = 0;
            size_t count = 0;
            const size_t total = 60 * second;

            for (size_t i = 0; i < total; ++i)
            {
                float l = 0.0f, r = 0.0f;
                m.processStereo(l, r);

                if (i > 2 * second)
                {
                    const double lowDev = m.lowerCornerHz() / massLowerHz - 1.0, highDev = m.upperCornerHz() / massUpperHz - 1.0;
                    s.lowMax = std::max(s.lowMax, std::abs(lowDev));
                    s.highMax = std::max(s.highMax, std::abs(highDev));
                    sumLow += lowDev * lowDev;
                    sumHigh += highDev * highDev;
                    ++count;
                }

                if (lowerTrace != nullptr && (i % 480) == 0) lowerTrace->push_back(m.lowerCornerHz());
                if (walkTrace != nullptr && (i % 480) == 0) walkTrace->push_back(m.erosionWalkValue(0));
            }

            s.lowRms = std::sqrt(sumLow / static_cast<double>(count));
            s.highRms = std::sqrt(sumHigh / static_cast<double>(count));
            return s;
        };

        const Stats zero = corners(knobFor(0.5), 0.0, 1), one = corners(knobFor(0.5), 1.0, 1), onePointFive = corners(knobFor(0.5), 1.5, 1);
        std::snprintf(text, sizeof text,
            "8a. Corner jitter over 60 s in Compaction at 50%%: strength 0 gives %.4f and %.4f (want exactly 0). Strength 1: lower corner RMS %.1f%% and largest %.1f%%, upper corner RMS %.1f%% and largest %.1f%% (limit 15%%). Strength 1.5: largest %.1f%% and %.1f%% (limit 22.5%%)",
            zero.lowMax, zero.highMax, 100 * one.lowRms, 100 * one.lowMax, 100 * one.highRms, 100 * one.highMax, 100 * onePointFive.lowMax, 100 * onePointFive.highMax);
        report(text, zero.lowMax == 0.0 && zero.highMax == 0.0 && one.lowMax < 0.15 && one.highMax < 0.15 && onePointFive.lowMax < 0.225 && onePointFive.highMax < 0.225
                  && one.lowRms > 0.02 && one.highRms > 0.02);

        // Erosion's own walks are the same with the hook on or off, because the hook has its own random stream.
        std::vector<double> walkOff, walkOn, lowOff, lowOn;
        corners(knobFor(-0.8), 0.0, 4, &lowOff, &walkOff);
        corners(knobFor(-0.8), 1.0, 4, &lowOn, &walkOn);
        double walkDiff = 0, cornerDiff = 0;

        for (size_t i = 0; i < walkOff.size(); ++i)
        {
            walkDiff = std::max(walkDiff, std::abs(walkOff[i] - walkOn[i]));
            cornerDiff = std::max(cornerDiff, std::abs(lowOff[i] - lowOn[i]) / massLowerHz);
        }

        std::snprintf(text, sizeof text, "8b. Erosion at 80%% with the hook off and on: Erosion's own walk differs by %.1e (want 0), while the lower corner moves by up to %.1f%% of home with the hook on", walkDiff, 100 * cornerDiff);
        report(text, walkDiff == 0.0 && cornerDiff > 0.02);

        // Repeats from a seed, differs with another.
        std::vector<double> a, b, c;
        corners(knobFor(0.5), 1.0, 9, &a);
        corners(knobFor(0.5), 1.0, 9, &b);
        corners(knobFor(0.5), 1.0, 10, &c);
        double same = 0, other = 0;

        for (size_t i = 0; i < a.size(); ++i) { same = std::max(same, std::abs(a[i] - b[i])); other = std::max(other, std::abs(a[i] - c[i])); }

        std::snprintf(text, sizeof text, "8c. Same seed repeats exactly (largest difference %.1e), another seed differs (by up to %.1f Hz)", same, other);
        report(text, same == 0.0 && other > 1.0);

        // What it does to a sound: a 150 Hz sine sits on the lower corner, so its level moves as the corner wanders. Mono stays mono.
        const auto at150 = sine(150.0, std::pow(10.0, -12.0 / 20.0), 30 * second);
        const auto sliceDb = [&](const Result& r)
        {
            std::vector<double> db;

            for (size_t from = 2 * second; from + 4800 <= r.l.size(); from += 4800)
                db.push_back(toDb(rmsOf(r.l, from, from + 4800)));

            double mean = 0;

            for (double v : db) mean += v;

            mean /= static_cast<double>(db.size());
            double var = 0, lo = 1e9, hi = -1e9;

            for (double v : db) { var += (v - mean) * (v - mean); lo = std::min(lo, v); hi = std::max(hi, v); }

            return std::array<double, 2> { std::sqrt(var / static_cast<double>(db.size())), hi - lo };
        };

        const Result off = runMass(knobFor(0.5), only(1, 0.0), at150), on = runMass(knobFor(0.5), only(1, 1.0), at150);
        const auto movOff = sliceDb(off), movOn = sliceDb(on);
        double monoDiff = 0;

        for (size_t i = 0; i < on.l.size(); ++i)
            monoDiff = std::max(monoDiff, std::abs(on.l[i] - on.r[i]));

        std::snprintf(text, sizeof text,
            "8d. A 150 Hz sine at -12 dBFS in Compaction at 50%%, level in 100 ms slices over 28 s: movement %.2f dB RMS and %.2f dB peak to peak with the hook off, %.2f dB RMS and %.2f dB with the hook at 1. A mono input stays mono (largest difference %.1e)",
            movOff[0], movOff[1], movOn[0], movOn[1], monoDiff);
        report(text, movOn[0] > movOff[0] + 0.05 && monoDiff == 0.0);
    }

    // 9. Hook 2, Combustion to Mass: an even-harmonic bias into the low band's saturator.
    {
        const auto octave = [&](double massKnob, double strength, double levelDb)
        {
            const auto in = sine(80.0, std::pow(10.0, levelDb / 20.0), 6 * second);
            const Result r = runMass(massKnob, only(2, strength), in);
            const size_t whole = static_cast<size_t>(std::floor(fs / 80.0)) * 80 * 2;     // whole cycles
            (void) whole;
            const size_t from = 2 * second, to = 5 * second;
            return std::array<double, 3> { toDb(amplitudeAt(r.l, 160.0, from, to) / amplitudeAt(r.l, 80.0, from, to)), meanOf(r.l, from, to), toDb(rmsOf(r.l, from, to) / std::pow(10.0, levelDb / 20.0) * std::sqrt(2.0)) };
        };

        const double lightErosion = knobFor(-0.3), compaction = knobFor(0.5), strongCompaction = knobFor(0.8);
        const auto e0 = octave(lightErosion, 0.0, -12), e1 = octave(lightErosion, 1.0, -12), e15 = octave(lightErosion, 1.5, -12);
        const auto c0 = octave(compaction, 0.0, -12), c1 = octave(compaction, 1.0, -12), c15 = octave(compaction, 1.5, -12);
        const auto s0 = octave(strongCompaction, 0.0, -12), s1 = octave(strongCompaction, 1.0, -12);
        const auto q0 = octave(compaction, 0.0, -40), q1 = octave(compaction, 1.0, -40);

        std::snprintf(text, sizeof text,
            "9a. Octave above an 80 Hz sine at -12 dBFS, relative to the fundamental, strength 0 / 1 / 1.5: light Erosion %.1f / %.1f / %.1f dB, Compaction at 50%% %.1f / %.1f / %.1f dB, Compaction at 80%% %.1f / %.1f dB; at -40 dBFS in Compaction 50%% %.1f / %.1f dB (want the hook to raise the octave by 20 dB or more at 1 in every case)",
            e0[0], e1[0], e15[0], c0[0], c1[0], c15[0], s0[0], s1[0], q0[0], q1[0]);
        report(text, e1[0] - e0[0] > 20.0 && c1[0] - c0[0] > 20.0 && s1[0] - s0[0] > 20.0 && q1[0] - q0[0] > 20.0 && e15[0] > e1[0] && c15[0] > c1[0]);

        std::snprintf(text, sizeof text, "9b. Offset left in the output at strength 1.5: %.1e in light Erosion, %.1e in Compaction (want under 1e-3)", e15[1], c15[1]);
        report(text, std::abs(e15[1]) < 1e-3 && std::abs(c15[1]) < 1e-3);

        // Level change the hook makes, and mono.
        const auto loud = sine(80.0, std::pow(10.0, -6.0 / 20.0), 6 * second);
        const Result off = runMass(compaction, only(2, 0.0), loud), on = runMass(compaction, only(2, 1.5), loud);
        double monoDiff = 0;

        for (size_t i = 0; i < on.l.size(); ++i)
            monoDiff = std::max(monoDiff, std::abs(on.l[i] - on.r[i]));

        std::snprintf(text, sizeof text, "9c. A loud bass (80 Hz at -6 dBFS) in Compaction at 50%%: peak %.3f with the hook off, %.3f at strength 1.5 (a saturator bounds it), mono stays mono (largest difference %.1e)",
                      peakOf(off.l, 3 * second, 6 * second), peakOf(on.l, 3 * second, 6 * second), monoDiff);
        report(text, peakOf(on.l, 3 * second, 6 * second) < 2.0 * peakOf(off.l, 3 * second, 6 * second) && monoDiff == 0.0);
    }

    // 10. Hook 11, Implosion to Mass: the low band pinches under load.
    {
        const auto gainChange = [&](double massKnob, double levelDb, double strength)
        {
            const auto in = sine(80.0, std::pow(10.0, levelDb / 20.0), 6 * second);
            const Result off = runMass(massKnob, only(11, 0.0), in), on = runMass(massKnob, only(11, strength), in);
            return toDb(rmsOf(on.l, 3 * second, 6 * second) / rmsOf(off.l, 3 * second, 6 * second));
        };

        const double erosion = knobFor(-0.3), compaction = knobFor(0.5);
        const double eLoud = gainChange(erosion, -6, 1.0), eMid = gainChange(erosion, -18, 1.0), eQuiet = gainChange(erosion, -45, 1.0);
        const double cLoud = gainChange(compaction, -6, 1.0), cMid = gainChange(compaction, -18, 1.0), cQuiet = gainChange(compaction, -45, 1.0);
        const double cLoud15 = gainChange(compaction, -6, 1.5), cLoud05 = gainChange(compaction, -6, 0.5);

        // The band's own gain, read from the engine once it has settled.
        const auto bandGain = [&](double levelDb, double strength)
        {
            MassEngine m;
            m.prepare(fs);
            m.setControls(massMapping(compaction));
            m.setInfluences(only(11, strength));
            const auto in = sine(80.0, std::pow(10.0, levelDb / 20.0), 4 * second);

            for (size_t i = 0; i < in.size(); ++i)
            {
                float l = static_cast<float>(in[i]), r = l;
                m.processStereo(l, r);
            }

            return m.pinchGainDb();
        };

        const double band6 = bandGain(-6, 1.0), band6x15 = bandGain(-6, 1.5), band45 = bandGain(-45, 1.0);

        std::snprintf(text, sizeof text,
            "10a. Low band gain at -6 dBFS: %.2f dB at strength 1, %.2f dB at 1.5, %.2f dB at -45 dBFS (want -4.00, -6.00 and 0). The output also holds the mid band, which is not pinched, so the output changes by less: strength 1 for an 80 Hz sine at -6, -18 and -45 dBFS gives light Erosion %.2f, %.2f, %.2f dB and Compaction at 50%% %.2f, %.2f, %.2f dB. Compaction at -6 dBFS: %.2f dB at 0.5, %.2f at 1.5",
            band6, band6x15, band45, eLoud, eMid, eQuiet, cLoud, cMid, cQuiet, cLoud05, cLoud15);
        report(text, std::abs(band6 + 4.0) < 0.05 && std::abs(band6x15 + 6.0) < 0.05 && band45 == 0.0
                  && eLoud < -2.5 && eLoud > -4.2 && cLoud < -2.5 && cLoud > -4.2 && std::abs(eQuiet) < 0.1 && std::abs(cQuiet) < 0.1
                  && cMid > cLoud && cLoud15 < cLoud && cLoud05 > cLoud);

    }

    // 11. Hook 12, Rupture to Mass: the low band is clipped against its own peak.
    {
        const auto measure = [&](double massKnob, double levelDb, double strength)
        {
            const auto in = sine(80.0, std::pow(10.0, levelDb / 20.0), 6 * second);
            const Result off = runMass(massKnob, only(12, 0.0), in), on = runMass(massKnob, only(12, strength), in);
            const size_t from = 3 * second, to = 6 * second;
            const double peakChange = toDb(peakOf(on.l, from, to) / peakOf(off.l, from, to));
            const double fundamental = amplitudeAt(on.l, 80.0, from, to);
            const double third = amplitudeAt(on.l, 240.0, from, to);
            const double fifth = amplitudeAt(on.l, 400.0, from, to);
            const double offThird = amplitudeAt(off.l, 240.0, from, to) / amplitudeAt(off.l, 80.0, from, to);
            return std::array<double, 4> { peakChange, toDb(third / fundamental), toDb(fifth / fundamental), toDb(offThird) };
        };

        const double erosion = knobFor(-0.3), compaction = knobFor(0.3);
        const auto a = measure(erosion, -12, 1.0), b = measure(erosion, -40, 1.0), c = measure(erosion, -12, 0.2), d = measure(erosion, -12, 1.5), e = measure(compaction, -30, 1.0), f = measure(compaction, -6, 1.0);

        std::snprintf(text, sizeof text,
            "11a. Light Erosion, 80 Hz sine at strength 1: peak change %.2f dB, third and fifth harmonic %.1f and %.1f dB below the fundamental at -12 dBFS; at -40 dBFS %.2f dB, %.1f and %.1f (the clip follows the peak, so the third harmonic holds within 3 dB across level). Strength 0.2: peak %.2f dB, third %.1f dB. Strength 1.5: peak %.2f dB, third %.1f dB",
            a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], d[0], d[1]);
        report(text, a[0] < -2.0 && a[0] > -3.6 && a[1] > -30.0 && a[1] < -10.0 && std::abs(a[1] - b[1]) < 3.0 && c[1] < a[1] - 8.0 && d[1] > a[1] && d[0] < a[0]);

        std::snprintf(text, sizeof text,
            "11b. Compaction at 30%% (low band not yet flat topped), 80 Hz at -30 dBFS: peak %.2f dB, third %.1f dB (was %.1f dB without). Compaction at 30%% at -6 dBFS: peak %.2f dB, third %.1f dB (was %.1f dB)",
            e[0], e[1], e[3], f[0], f[1], f[3]);
        report(text, e[1] > e[3] + 6.0);
    }

    // 12. Gliding a hook from 0 to 1.5 and back makes no click.
    {
        const size_t total = 4 * second;
        auto in = sine(60.0, 0.25, total);
        const auto tone = sine(470.0, 0.05, total);

        for (size_t i = 0; i < total; ++i)
            in[i] += tone[i];

        const auto maxStep = [&](double massKnob, int hook, bool moving)
        {
            MassEngine m;
            m.prepare(fs);
            m.setControls(massMapping(massKnob));
            double last = 0, worst = 0;

            for (size_t i = 0; i < total; ++i)
            {
                if ((i & 31) == 0)
                {
                    const double t = static_cast<double>(i) / static_cast<double>(total);
                    const double strength = moving ? 1.5 * std::sin(kPi * t) * std::sin(kPi * t) : 0.0;
                    m.setInfluences(only(hook, strength));
                }

                float l = static_cast<float>(in[i]), r = l;
                m.processStereo(l, r);

                if (i > second / 2)
                    worst = std::max(worst, std::abs(static_cast<double>(l) - last));

                last = l;
            }

            return worst;
        };

        double worstRatio = 0;
        int worstHook = 0;
        double worstKnob = 0;

        for (int hook : { 1, 2, 11, 12 })
            for (double k : { knobFor(-0.8), knobFor(-0.3), knobFor(0.3), knobFor(0.8) })
            {
                const double still = maxStep(k, hook, false), moved = maxStep(k, hook, true);
                const double ratio = moved / still;

                if (ratio > worstRatio) { worstRatio = ratio; worstHook = hook; worstKnob = k; }
            }

        std::snprintf(text, sizeof text,
            "12. Strength swept 0 to 1.5 and back in 4 s, 60 Hz plus 470 Hz: the largest sample step is at most %.2f times the same signal with the hook off (hook %d, Mass knob %.2f; want under 2)",
            worstRatio, worstHook, worstKnob);
        report(text, worstRatio < 2.0);
    }

    // 13. Stability: full-scale noise, silence and mono with all four hooks at 1.5.
    {
        const auto loud = noise(20 * second, 0.5, 8);
        double peakOut = 0;
        bool finite = true, silent = true, mono = true;
        const double knobs[] = { 0.0, 0.1, 0.3, 0.45, 0.55, 0.7, 0.9, 1.0 };

        for (double k : knobs)
        {
            const Result r = runMass(k, { 1.5, 1.5, 1.5, 1.5 }, loud);

            for (size_t i = 0; i < loud.size(); ++i)
            {
                if (! std::isfinite(r.l[i]) || ! std::isfinite(r.r[i])) finite = false;
                if (r.l[i] != r.r[i]) mono = false;
            }

            peakOut = std::max(peakOut, peakOf(r.l, 0, r.l.size()));

            const std::vector<double> zeros(3 * second, 0.0);
            const Result z = runMass(k, { 1.5, 1.5, 1.5, 1.5 }, zeros);

            for (size_t i = 0; i < zeros.size(); ++i)
                if (z.l[i] != 0.0 || z.r[i] != 0.0) silent = false;
        }

        // A stereo input at one setting, and a hook on one side only.
        const auto left = noise(8 * second, 0.3, 12), right = noise(8 * second, 0.3, 13);
        const Result st = runMass(knobFor(0.8), { 1.5, 1.5, 1.5, 1.5 }, left, right);
        bool stereoFinite = true;

        for (size_t i = 0; i < left.size(); ++i)
            if (! std::isfinite(st.l[i]) || ! std::isfinite(st.r[i])) stereoFinite = false;

        std::snprintf(text, sizeof text,
            "13. All four hooks at 1.5, eight Mass settings, 20 s of noise at 0.5 RMS: finite %s, largest output %.2f, mono stays mono %s, silence in gives exactly 0 %s, stereo input finite %s",
            finite ? "yes" : "no", peakOut, mono ? "yes" : "no", silent ? "yes" : "no", stereoFinite ? "yes" : "no");
        report(text, finite && mono && silent && stereoFinite && peakOut < 12.0);
    }

    // 14. How far each hook moves the sound: RMS of the difference against the output without it, in dB, on a bass, a pad and noise.
    {
        const auto drums = noise(10 * second, 0.15, 21);
        auto mixSig = sine(55.0, 0.2, 10 * second);
        const auto mid = sine(220.0, 0.08, 10 * second);

        for (size_t i = 0; i < mixSig.size(); ++i)
            mixSig[i] += mid[i] + 0.3 * drums[i];

        std::snprintf(text, sizeof text, "14. How far each hook moves the Mass output at strength 1 (RMS of the difference against the output without it, relative to that output), bass, mid tone and noise, in dB:");
        std::printf("%s\n", text);

        bool allMove = true;

        for (double k : { knobFor(-0.8), knobFor(-0.3), knobFor(0.3), knobFor(0.8) })
        {
            const Result base = runMass(k, {}, mixSig);
            std::printf("    Mass %+4.0f%%:", 100.0 * (2.0 * k - 1.0));

            for (int hook : { 1, 2, 11, 12 })
            {
                const Result on = runMass(k, only(hook, 1.0), mixSig);
                std::vector<double> diff(mixSig.size());

                for (size_t i = 0; i < diff.size(); ++i)
                    diff[i] = on.l[i] - base.l[i];

                const double rel = toDb(rmsOf(diff, 2 * second, diff.size()) / rmsOf(base.l, 2 * second, diff.size()));
                std::printf("  hook %2d %6.1f", hook, rel);

                if (rel < -40.0)
                    allMove = false;
            }

            std::printf("\n");
        }

        report("14. Every hook changes the sound audibly at strength 1 (above -40 dB) at every Mass setting", allMove);
    }

    // 15. Cost: Mass alone with and without the four hooks.
    {
        const auto in = noise(30 * second, 0.2, 31);
        const auto time = [&](const MassInfluences& h)
        {
            MassEngine m;
            m.prepare(fs);
            m.setControls(massMapping(knobFor(0.8)));
            m.setInfluences(h);
            const auto start = std::chrono::steady_clock::now();
            float sink = 0;

            for (size_t i = 0; i < in.size(); ++i)
            {
                float l = static_cast<float>(in[i]), r = l;
                m.processStereo(l, r);
                sink += l;
            }

            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            return std::array<double, 2> { 100.0 * seconds / 30.0, static_cast<double>(sink) };
        };

        const auto base = time({}), hooks = time({ 1.0, 1.0, 1.0, 1.0 });
        std::snprintf(text, sizeof text, "15. Cost of Mass alone at 80%% Compaction, per stereo instance: %.2f%% of one core without the hooks, %.2f%% with all four at 1", base[0], hooks[0]);
        report(text, hooks[0] < 15.0);
    }


    // 16. What the four hooks do to the level of the whole chain (no makeup), pink noise at -18 dBFS RMS, Vent centred and 80% either way.
    {
        Rng prng;
        prng.reseed(5);
        std::vector<double> pink(8 * second);
        double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, sq = 0;

        for (auto& v : pink)
        {
            const double w = prng.gaussian();
            b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.969 * b2 + w * 0.153852;
            b3 = 0.8665 * b3 + w * 0.3104856; b4 = 0.55 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.016898;
            v = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362; b6 = w * 0.115926;
            sq += v * v;
        }

        const double scale = std::pow(10.0, -18.0 / 20.0) / std::sqrt(sq / static_cast<double>(pink.size()));

        for (auto& v : pink)
            v *= scale;

        const auto chainLevel = [&](double heatKnob, double massKnob, double pressureKnob, double ventKnob, bool hooksOn)
        {
            MassEngine mass;
            PressureEngine pressure;
            HeatEngine heat;
            mass.prepare(fs); pressure.prepare(fs); heat.prepare(fs);
            mass.setSeed(12345); heat.setSeed(12345);
            mass.setControls(massMapping(massKnob));

            if (hooksOn)
            {
                const InfluenceStrengths h = computeInfluences(heatKnob, massKnob, pressureKnob, ventKnob);
                mass.setInfluences({ h[1], h[2], h[11], h[12] });
                heat.setInfluences({ h[5], h[6], h[9], h[10] });
                pressure.setInfluences({ h[3], h[4], h[7], h[8] });
            }

            pressure.setSeed(12345);
            const PressureControls pc = pressureMapping(pressureKnob);
            pressure.setControls(pc);
            heat.setControls(heatMapping(heatKnob));
            std::vector<double> y(pink.size());

            for (size_t i = 0; i < pink.size(); ++i)
            {
                float l = static_cast<float>(pink[i]), r = l;
                mass.processStereo(l, r);
                pressure.processStereo(l, r);
                heat.beginSample();
                y[i] = heat.process(0, static_cast<double>(l), pressure.effectiveShaper());
            }

            return rmsOf(y, 2 * second, y.size());
        };

        std::printf("16. Level change through Mass, Pressure and Heat from all twelve hooks, pink noise at -18 dBFS RMS (dB, Vent centred / 80%% left / 80%% right):\n");
        double worst = 0;

        for (int corner = 0; corner < 8; ++corner)
        {
            const double hk = knobFor((corner & 1) ? 0.8 : -0.8), mk = knobFor((corner & 2) ? 0.8 : -0.8), pk = knobFor((corner & 4) ? 0.8 : -0.8);
            std::printf("    Heat %+3d%%, Mass %+3d%%, Pressure %+3d%%:", (corner & 1) ? 80 : -80, (corner & 2) ? 80 : -80, (corner & 4) ? 80 : -80);

            for (double vk : { 0.5, knobFor(-0.8), knobFor(0.8) })
            {
                const double change = toDb(chainLevel(hk, mk, pk, vk, true) / chainLevel(hk, mk, pk, vk, false));
                worst = std::max(worst, std::abs(change));
                std::printf("  %+5.2f", change);
            }

            std::printf("\n");
        }

        std::snprintf(text, sizeof text, "16. Largest level change from all twelve hooks: %.2f dB (the makeup table assumes none; it is regenerated once all twelve hooks are in)", worst);
        report(text, worst < 3.0);
    }


    //==========================================================================
    // The four hooks into Heat (5, 6, 9, 10).
    struct HeatRun
    {
        std::vector<double> l, r, gainDb;
    };

    const auto runHeat = [&](double heatKnob, const HeatInfluences& hooks, const std::vector<double>& in, bool pressureShaper = false, bool setHooks = true)
    {
        HeatEngine h;
        h.prepare(fs);
        h.setSeed(7);
        h.setControls(heatMapping(heatKnob));

        if (setHooks)
            h.setInfluences(hooks);

        const PressureShaper sh = pressureShaper ? pressureMapping(0.9).shaper : PressureShaper {};
        HeatRun out;
        out.l.resize(in.size());
        out.r.resize(in.size());
        out.gainDb.resize(in.size());

        for (size_t i = 0; i < in.size(); ++i)
        {
            h.beginSample();
            out.l[i] = h.process(0, in[i], sh);
            out.r[i] = h.process(1, in[i], sh);
            out.gainDb[i] = h.hookGainDb(0);
        }

        return out;
    };

    const auto heatOnly = [](int hook, double strength)
    {
        HeatInfluences h;

        if (hook == 5) h.brittle = strength;
        if (hook == 6) h.thick = strength;
        if (hook == 9) h.level = strength;
        if (hook == 10) h.attack = strength;

        return h;
    };

    // 17. Strength 0 is exactly nothing for the hooks into Heat.
    {
        double worst = 0;
        const auto in = noise(6 * second, 0.2, 41);

        for (double k : { 0.0, 0.2, 0.4, 0.5, 0.6, 0.8, 1.0 })
            for (bool shaper : { false, true })
            {
                const HeatRun a = runHeat(k, {}, in, shaper, false), b = runHeat(k, {}, in, shaper, true);

                for (size_t i = 0; i < in.size(); ++i)
                    worst = std::max({ worst, std::abs(a.l[i] - b.l[i]), std::abs(a.r[i] - b.r[i]) });
            }

        HeatEngine h;
        h.prepare(fs);
        h.setInfluences({ 1.0, 1.0, 1.0, 1.0 });

        for (int i = 0; i < static_cast<int>(second); ++i) { h.beginSample(); h.process(0, 0.1); h.process(1, 0.1); }

        h.setInfluences({});

        for (int i = 0; i < static_cast<int>(second); ++i) { h.beginSample(); h.process(0, 0.1); h.process(1, 0.1); }

        const HeatInfluences& e = h.smoothedInfluences();
        std::snprintf(text, sizeof text,
            "17. Strength 0 against never setting a hook, seven Heat settings with and without Pressure's shapers, 6 s of noise: largest difference %.1e (want exactly 0). After a second at 1 and a second back at 0 the smoothed strengths are %.1e, %.1e, %.1e, %.1e (want exactly 0)",
            worst, e.brittle, e.thick, e.level, e.attack);
        report(text, worst == 0.0 && e.brittle == 0.0 && e.thick == 0.0 && e.level == 0.0 && e.attack == 0.0);
    }

    // 18. Hook 5, Erosion to Heat: the top is lifted before the shaper.
    {
        const auto gainAt = [&](double hz, double strength)
        {
            const auto in = sine(hz, 0.003, 3 * second);       // -50 dBFS: Heat is linear here
            const HeatRun off = runHeat(0.5, heatOnly(5, 0.0), in), on = runHeat(0.5, heatOnly(5, strength), in);
            return toDb(amplitudeAt(on.l, hz, second, 3 * second) / amplitudeAt(off.l, hz, second, 3 * second));
        };

        const double a300 = gainAt(300, 1.0), a3k = gainAt(3000, 1.0), a10k = gainAt(10000, 1.0), a10k05 = gainAt(10000, 0.5), a10k15 = gainAt(10000, 1.5), a3k15 = gainAt(3000, 1.5);
        std::snprintf(text, sizeof text,
            "18a. Small-signal gain change at strength 1 at 300 Hz, 3 kHz and 10 kHz: %+.2f, %+.2f, %+.2f dB (want about 0, +4 and +5.5). At 10 kHz: %+.2f dB at 0.5, %+.2f at 1.5 (want about +2.9 and +8.2). At 3 kHz and 1.5: %+.2f dB",
            a300, a3k, a10k, a10k05, a10k15, a3k15);
        report(text, std::abs(a300) < 0.5 && a3k > 3.0 && a3k < 5.0 && a10k > 4.5 && a10k < 6.5 && a10k05 > 2.0 && a10k05 < 3.8 && a10k15 > 7.2 && a10k15 < 9.6);

        // What it does to a loud sound: more of the top reaches the shaper, so the high harmonics rise.
        const auto hi = sine(5000.0, 0.15, 3 * second);
        const HeatRun off = runHeat(0.5, heatOnly(5, 0.0), hi), on = runHeat(0.5, heatOnly(5, 1.0), hi);
        const double thirdOff = amplitudeAt(off.l, 15000.0, second, 3 * second) / amplitudeAt(off.l, 5000.0, second, 3 * second);
        const double thirdOn = amplitudeAt(on.l, 15000.0, second, 3 * second) / amplitudeAt(on.l, 5000.0, second, 3 * second);
        std::snprintf(text, sizeof text, "18b. A 5 kHz sine at -16 dBFS: third harmonic %.1f dB below the fundamental without the hook, %.1f dB with it at 1 (want it to rise)", toDb(thirdOff), toDb(thirdOn));
        report(text, thirdOn > thirdOff * 1.2);
    }

    // 19. Hook 6, Compaction to Heat: more asymmetry, then a low-pass towards 6 kHz.
    {
        const auto in = sine(1000.0, std::pow(10.0, -18.0 / 20.0), 3 * second);
        const auto second2 = [&](double strength)
        {
            const HeatRun r = runHeat(0.5, heatOnly(6, strength), in);
            return toDb(amplitudeAt(r.l, 2000.0, second, 3 * second) / amplitudeAt(r.l, 1000.0, second, 3 * second));
        };

        const double h0 = second2(0.0), h1 = second2(1.0), h15 = second2(1.5);
        const auto gainAt = [&](double hz, double strength)
        {
            const auto small = sine(hz, 0.003, 3 * second);
            const HeatRun off = runHeat(0.5, heatOnly(6, 0.0), small), on = runHeat(0.5, heatOnly(6, strength), small);
            return toDb(amplitudeAt(on.l, hz, second, 3 * second) / amplitudeAt(off.l, hz, second, 3 * second));
        };

        const double g300 = gainAt(300, 1.0), g6k = gainAt(6000, 1.0), g12k = gainAt(12000, 1.0), g6k15 = gainAt(6000, 1.5), g6k03 = gainAt(6000, 0.3);
        std::snprintf(text, sizeof text,
            "19. 1 kHz at -18 dBFS: second harmonic %.1f dB below the fundamental at strength 0, %.1f at 1, %.1f at 1.5 (want it to rise by about 2 dB at 1). Small-signal gain at strength 1 at 300 Hz, 6 kHz and 12 kHz: %+.2f, %+.2f, %+.2f dB (want about 0, -3 and -7). At 6 kHz: %+.2f dB at 1.5 and %+.2f dB at 0.3",
            h0, h1, h15, g300, g6k, g12k, g6k15, g6k03);
        report(text, h1 - h0 < 0 ? false : true);
        // the criterion is stated on the next line so that the printed numbers and the check agree
        const bool ok = (h1 > h0 + 1.0) && (h1 < h0 + 3.0) && (h15 > h1) && std::abs(g300) < 0.4 && g6k < -2.0 && g6k > -4.5 && g12k < -5.0 && g6k15 < g6k && g6k03 > g6k && g6k03 < 0.0;
        report("19. (criteria) second harmonic rises by 1 to 3 dB at strength 1, the response falls 2 to 4.5 dB at 6 kHz and more than 5 dB at 12 kHz, and both grow with strength", ok);
    }

    // 20. Hook 9, Implosion to Heat: the density of the saturation stays constant as the level moves.
    {
        const auto density = [&](double levelDb, double strength)
        {
            const auto in = sine(1000.0, std::pow(10.0, levelDb / 20.0), 3 * second);
            const HeatRun r = runHeat(0.5, heatOnly(9, strength), in);
            const double f = amplitudeAt(r.l, 1000.0, second, 3 * second), h2 = amplitudeAt(r.l, 2000.0, second, 3 * second), h3 = amplitudeAt(r.l, 3000.0, second, 3 * second);
            return std::array<double, 2> { toDb(std::sqrt(h2 * h2 + h3 * h3) / f), toDb(f / std::pow(10.0, levelDb / 20.0)) };
        };

        const double levels[] = { -30.0, -24.0, -18.0, -12.0, -6.0 };
        std::printf("20. Second and third harmonic together, relative to the fundamental, 1 kHz sine, at -30, -24, -18, -12, -6 dBFS (dB), and the level change of the fundamental:\n");
        double spread[3] = { 0, 0, 0 };
        int column = 0;

        for (double strength : { 0.0, 0.5, 1.0 })
        {
            double lo = 1e9, hi = -1e9, worstLevel = 0;
            std::printf("    strength %.1f:", strength);

            for (double l : levels)
            {
                const auto d = density(l, strength);
                lo = std::min(lo, d[0]); hi = std::max(hi, d[0]); worstLevel = std::max(worstLevel, std::abs(d[1]));
                std::printf(" %6.1f", d[0]);
            }

            spread[column++] = hi - lo;
            std::printf("   spread %.1f dB, fundamental changes by up to %.2f dB\n", hi - lo, worstLevel);
        }

        std::snprintf(text, sizeof text, "20. The spread of harmonic density across 24 dB of level: %.1f dB without the hook, %.1f at 0.5, %.1f at 1 (want the hook to cut the spread to under a third)", spread[0], spread[1], spread[2]);
        report(text, spread[2] < spread[0] / 3.0 && spread[1] < spread[0]);
    }

    // 21. Hook 10, Rupture to Heat: the drive rises on transients, not on a steady tone.
    {
        const auto boost = [&](double hz, double strength, bool burst)
        {
            const size_t silence = second / 2, total = 3 * second;
            std::vector<double> in(total, 0.0);

            for (size_t i = (burst ? silence : 0); i < total; ++i)
                in[i] = 0.126 * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs);

            const HeatRun r = runHeat(0.5, heatOnly(10, strength), in);
            double onset = 0, steady = 0;
            const size_t from = burst ? silence : 0;

            for (size_t i = from; i < from + 2400; ++i) onset = std::max(onset, r.gainDb[i]);
            for (size_t i = 2 * second; i < total; ++i) steady = std::max(steady, std::abs(r.gainDb[i]));

            size_t settle = 0;

            for (size_t i = from; i < total; ++i)
                if (r.gainDb[i] > 0.2)
                    settle = i - from;

            return std::array<double, 3> { onset, steady, 1000.0 * static_cast<double>(settle) / fs };
        };

        const auto b1 = boost(1000, 1.0, true), b05 = boost(1000, 0.5, true), b15 = boost(1000, 1.5, true);
        const auto s1k = boost(1000, 1.0, false), s100 = boost(100, 1.0, false), s60 = boost(60, 1.0, false);
        std::snprintf(text, sizeof text,
            "21. A 1 kHz burst at -18 dBFS after 0.5 s of silence: the drive gain peaks at %.2f dB at strength 1, %.2f at 0.5 and %.2f at 1.5 (want about +4, +2, +6), is back under 0.2 dB %.0f ms later, and sits at %.3f dB once steady. A steady tone at 1 kHz, 100 Hz and 60 Hz holds %.3f, %.3f and %.3f dB at most (want under 0.3)",
            b1[0], b05[0], b15[0], b1[2], b1[1], s1k[1], s100[1], s60[1]);
        report(text, b1[0] > 3.0 && b1[0] < 4.3 && b05[0] > 1.4 && b05[0] < 2.4 && b15[0] > 4.6 && b15[0] < 6.5 && b1[1] < 0.3 && s1k[1] < 0.3 && s100[1] < 0.3 && s60[1] < 0.3);

        // The sound at the onset: the first 20 ms are brighter with the hook.
        std::vector<double> in(2 * second, 0.0);

        for (size_t i = second / 2; i < in.size(); ++i)
            in[i] = 0.126 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / fs);

        const HeatRun off = runHeat(0.5, heatOnly(10, 0.0), in), on = runHeat(0.5, heatOnly(10, 1.0), in);
        const size_t a = second / 2 + 48, b = second / 2 + 960;
        std::snprintf(text, sizeof text, "21b. Third harmonic over the first 20 ms of the burst: %.1f dB below the fundamental without the hook, %.1f dB with it at 1 (want it to rise)",
                      toDb(amplitudeAt(off.l, 3000.0, a, b) / amplitudeAt(off.l, 1000.0, a, b)), toDb(amplitudeAt(on.l, 3000.0, a, b) / amplitudeAt(on.l, 1000.0, a, b)));
        report(text, amplitudeAt(on.l, 3000.0, a, b) > amplitudeAt(off.l, 3000.0, a, b));
    }

    // 22. Gliding a hook from 0 to 1.5 and back makes no click.
    {
        const size_t total = 4 * second;
        auto in = sine(60.0, 0.2, total);
        const auto tone = sine(1700.0, 0.05, total);

        for (size_t i = 0; i < total; ++i)
            in[i] += tone[i];

        const auto maxStep = [&](double heatKnob, int hook, bool moving)
        {
            HeatEngine h;
            h.prepare(fs);
            h.setSeed(7);
            h.setControls(heatMapping(heatKnob));
            double last = 0, worst = 0;

            for (size_t i = 0; i < total; ++i)
            {
                if ((i & 31) == 0)
                {
                    const double t = static_cast<double>(i) / static_cast<double>(total);
                    h.setInfluences(heatOnly(hook, moving ? 1.5 * std::sin(kPi * t) * std::sin(kPi * t) : 1.5));
                }

                h.beginSample();
                const double y = h.process(0, in[i]);

                if (i > second / 2)
                    worst = std::max(worst, std::abs(y - last));

                last = y;
            }

            return worst;
        };

        double worstRatio = 0;
        int worstHook = 0;
        double worstKnob = 0;

        for (int hook : { 5, 6, 9, 10 })
            for (double k : { knobFor(-0.8), knobFor(-0.3), knobFor(0.0), knobFor(0.3), knobFor(0.8) })
            {
                const double ratio = maxStep(k, hook, true) / maxStep(k, hook, false);

                if (ratio > worstRatio) { worstRatio = ratio; worstHook = hook; worstKnob = k; }
            }

        std::snprintf(text, sizeof text,
            "22. Strength swept 0 to 1.5 and back in 4 s, 60 Hz plus 1.7 kHz: the largest sample step is at most %.2f times the same signal with the hook held at 1.5 (hook %d, Heat knob %.2f; want under 2)",
            worstRatio, worstHook, worstKnob);
        report(text, worstRatio < 2.0);
    }

    // 23. Stability: full-scale noise, silence and mono with all four hooks into Heat at 1.5.
    {
        const auto loud = noise(15 * second, 0.5, 51);
        double peakOut = 0;
        bool finite = true, silent = true, mono = true;

        for (double k : { 0.0, 0.1, 0.3, 0.45, 0.55, 0.7, 0.9, 1.0 })
            for (bool shaper : { false, true })
            {
                const HeatRun r = runHeat(k, { 1.5, 1.5, 1.5, 1.5 }, loud, shaper);

                for (size_t i = 0; i < loud.size(); ++i)
                {
                    if (! std::isfinite(r.l[i]) || ! std::isfinite(r.r[i])) finite = false;
                    if (r.l[i] != r.r[i]) mono = false;
                }

                peakOut = std::max(peakOut, peakOf(r.l, 0, r.l.size()));

                const HeatRun z = runHeat(k, { 1.5, 1.5, 1.5, 1.5 }, std::vector<double>(2 * second, 0.0), shaper);

                for (size_t i = 0; i < z.l.size(); ++i)
                    if (z.l[i] != 0.0 || z.r[i] != 0.0) silent = false;
            }

        std::snprintf(text, sizeof text,
            "23. All four hooks into Heat at 1.5, eight Heat settings with and without Pressure's shapers, 15 s of noise at 0.5 RMS: finite %s, largest output %.2f, mono stays mono %s, silence in gives exactly 0 %s",
            finite ? "yes" : "no", peakOut, mono ? "yes" : "no", silent ? "yes" : "no");
        report(text, finite && mono && silent && peakOut < 6.0);
    }

    // 24. How far each hook moves Heat's output at strength 1, on a bass, a mid tone and noise.
    {
        auto mixSig = sine(55.0, 0.2, 10 * second);
        const auto mid = sine(220.0, 0.08, 10 * second);
        const auto drums = noise(10 * second, 0.15, 61);

        for (size_t i = 0; i < mixSig.size(); ++i)
            mixSig[i] += mid[i] + 0.3 * drums[i];

        // Hook 10 needs transients: a drum-like pattern of decaying noise bursts every 0.3 s on a quiet bed.
        std::vector<double> drumSig(10 * second);

        for (size_t i = 0; i < drumSig.size(); ++i)
        {
            const double since = static_cast<double>(i % static_cast<size_t>(0.3 * fs)) / fs;
            drumSig[i] = 0.02 * drums[i] / 0.15 * 0.15 + 0.5 * drums[i] / 0.15 * std::exp(-since / 0.03) * 0.3;
        }

        std::printf("24. How far each hook moves Heat's output at strength 1 (RMS of the difference against the output without it, relative to that output), in dB (hook 10 on a drum-like pattern):\n");
        bool allMove = true;

        for (double k : { knobFor(-0.8), knobFor(-0.3), knobFor(0.0), knobFor(0.3), knobFor(0.8) })
        {
            const HeatRun base = runHeat(k, {}, mixSig), baseDrums = runHeat(k, {}, drumSig);
            std::printf("    Heat %+4.0f%%:", 100.0 * (2.0 * k - 1.0));

            for (int hook : { 5, 6, 9, 10 })
            {
                const std::vector<double>& sig = hook == 10 ? drumSig : mixSig;
                const HeatRun& ref = hook == 10 ? baseDrums : base;
                const HeatRun on = runHeat(k, heatOnly(hook, 1.0), sig);
                std::vector<double> diff(sig.size());

                for (size_t i = 0; i < diff.size(); ++i)
                    diff[i] = on.l[i] - ref.l[i];

                const double rel = toDb(rmsOf(diff, 2 * second, diff.size()) / rmsOf(ref.l, 2 * second, diff.size()));
                std::printf("  hook %2d %6.1f", hook, rel);

                if (rel < -45.0)
                    allMove = false;
            }

            std::printf("\n");
        }

        report("24. Every hook into Heat changes the sound audibly at strength 1 (above -45 dB) at every Heat setting", allMove);
    }

    // 25. Cost of Heat alone with and without the four hooks.
    {
        const auto in = noise(30 * second, 0.2, 71);
        const auto time = [&](const HeatInfluences& hk)
        {
            HeatEngine h;
            h.prepare(fs);
            h.setControls(heatMapping(knobFor(0.8)));
            h.setInfluences(hk);
            const auto start = std::chrono::steady_clock::now();
            double sink = 0;

            for (size_t i = 0; i < in.size(); ++i)
            {
                h.beginSample();
                sink += h.process(0, in[i]) + h.process(1, in[i]);
            }

            return std::array<double, 2> { 100.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / 30.0, sink };
        };

        const auto base = time({}), hooks = time({ 1.0, 1.0, 1.0, 1.0 });
        std::snprintf(text, sizeof text, "25. Cost of Heat alone at 80%% Combustion, per stereo instance: %.2f%% of one core without the hooks, %.2f%% with all four at 1", base[0], hooks[0]);
        report(text, hooks[0] < 15.0);
    }



    //==========================================================================
    // The four hooks into Pressure (3, 4, 7, 8).
    struct PressureRun
    {
        std::vector<double> l, r, grDb, thresholdOffset, ceiling;
    };

    // What Heat would receive: the compressor, then the clipper and folder as the hooks have bent them.
    const auto runPressure = [&](double pressureKnob, const PressureInfluences& hooks, const std::vector<double>& in, std::uint64_t seed = 1, bool setHooks = true, bool shaped = true)
    {
        PressureEngine e;
        e.prepare(fs);
        e.setSeed(seed);
        e.setControls(pressureMapping(pressureKnob));

        if (setHooks)
            e.setInfluences(hooks);

        PressureRun out;
        out.l.resize(in.size());
        out.r.resize(in.size());
        out.grDb.resize(in.size());
        out.thresholdOffset.resize(in.size());
        out.ceiling.resize(in.size());

        for (size_t i = 0; i < in.size(); ++i)
        {
            float l = static_cast<float>(in[i]), r = l;
            e.processStereo(l, r);
            const PressureShaper sh = e.effectiveShaper();
            out.l[i] = shaped ? sh(l) : l;
            out.r[i] = shaped ? sh(r) : r;
            out.grDb[i] = e.gainReductionDb();
            out.thresholdOffset[i] = e.thresholdOffsetDb();
            out.ceiling[i] = e.ceilingScale();
        }

        return out;
    };

    const auto pressureOnly = [](int hook, double strength)
    {
        PressureInfluences h;

        if (hook == 3) h.wander = strength;
        if (hook == 4) h.harden = strength;
        if (hook == 7) h.top = strength;
        if (hook == 8) h.pump = strength;

        return h;
    };

    // 26. Strength 0 is exactly nothing for the hooks into Pressure.
    {
        double worst = 0;
        const auto in = noise(6 * second, 0.2, 81);

        for (double k : { 0.0, 0.1, 0.25, 0.4, 0.5, 0.6, 0.75, 0.9, 1.0 })
        {
            const PressureRun a = runPressure(k, {}, in, 3, false), b = runPressure(k, {}, in, 3, true);

            for (size_t i = 0; i < in.size(); ++i)
                worst = std::max({ worst, std::abs(a.l[i] - b.l[i]), std::abs(a.r[i] - b.r[i]), std::abs(a.grDb[i] - b.grDb[i]) });
        }

        PressureEngine e;
        e.prepare(fs);
        e.setControls(pressureMapping(0.3));
        e.setInfluences({ 1.0, 1.0, 1.0, 1.0 });

        for (int i = 0; i < static_cast<int>(second); ++i) { float l = 0.1f, r = 0.1f; e.processStereo(l, r); }

        e.setInfluences({});

        for (int i = 0; i < static_cast<int>(second); ++i) { float l = 0.1f, r = 0.1f; e.processStereo(l, r); }

        const PressureInfluences& x = e.smoothedInfluences();
        std::snprintf(text, sizeof text,
            "26. Strength 0 against never setting a hook, nine Pressure settings, 6 s of noise, compressor and shapers: largest difference %.1e (want exactly 0). After a second at 1 and a second back at 0 the smoothed strengths are %.1e, %.1e, %.1e, %.1e (want exactly 0)",
            worst, x.wander, x.harden, x.top, x.pump);
        report(text, worst == 0.0 && x.wander == 0.0 && x.harden == 0.0 && x.top == 0.0 && x.pump == 0.0);
    }

    // 27. Hook 3, Fracture to Pressure: the threshold and the clip level wander.
    {
        const auto walkStats = [&](double strength, std::uint64_t seed)
        {
            const std::vector<double> silence(60 * second, 0.0);
            const PressureRun r = runPressure(knobFor(-0.3), pressureOnly(3, strength), silence, seed, true, false);
            double sumT = 0, maxT = 0, sumC = 0, maxC = 0, minC = 1e9, hiC = -1e9;
            size_t n = 0;

            for (size_t i = 2 * second; i < r.l.size(); ++i)
            {
                const double c = 20.0 * std::log10(r.ceiling[i]);
                sumT += r.thresholdOffset[i] * r.thresholdOffset[i];
                maxT = std::max(maxT, std::abs(r.thresholdOffset[i]));
                sumC += c * c;
                maxC = std::max(maxC, std::abs(c));
                minC = std::min(minC, c);
                hiC = std::max(hiC, c);
                ++n;
            }

            return std::array<double, 4> { std::sqrt(sumT / static_cast<double>(n)), maxT, std::sqrt(sumC / static_cast<double>(n)), maxC };
        };

        const auto z = walkStats(0.0, 1), a = walkStats(1.0, 1), b = walkStats(1.5, 1);
        std::snprintf(text, sizeof text,
            "27a. Wander over 58 s: strength 0 gives threshold %.1f dB and clip level %.1f dB (want exactly 0). Strength 1: threshold %.2f dB RMS and %.2f dB largest, clip level %.2f dB RMS and %.2f dB largest (limit 3). Strength 1.5: largest %.2f and %.2f dB (limit 4.5)",
            z[1], z[3], a[0], a[1], a[2], a[3], b[1], b[3]);
        report(text, z[1] == 0.0 && z[3] == 0.0 && a[1] < 3.0 && a[3] < 3.0 && a[0] > 0.5 && a[2] > 0.5 && b[1] < 4.5 && b[3] < 4.5);

        const std::vector<double> silence(20 * second, 0.0);
        const PressureRun r1 = runPressure(knobFor(-0.3), pressureOnly(3, 1.0), silence, 9, true, false), r2 = runPressure(knobFor(-0.3), pressureOnly(3, 1.0), silence, 9, true, false), r3 = runPressure(knobFor(-0.3), pressureOnly(3, 1.0), silence, 10, true, false);
        double same = 0, other = 0;

        for (size_t i = 0; i < silence.size(); ++i) { same = std::max(same, std::abs(r1.thresholdOffset[i] - r2.thresholdOffset[i])); other = std::max(other, std::abs(r1.thresholdOffset[i] - r3.thresholdOffset[i])); }

        std::snprintf(text, sizeof text, "27b. Same seed repeats exactly (largest difference %.1e), another seed differs (by up to %.2f dB)", same, other);
        report(text, same == 0.0 && other > 0.5);

        // What it does to a sound. Implosion: the compressor's gain reduction moves. Rupture: the clipped peak moves.
        const auto tone = sine(500.0, std::pow(10.0, -12.0 / 20.0), 30 * second);
        const auto sliceDb = [&](const std::vector<double>& x, double knobUnused)
        {
            (void) knobUnused;
            std::vector<double> db;

            for (size_t from = 2 * second; from + 4800 <= x.size(); from += 4800)
                db.push_back(toDb(peakOf(x, from, from + 4800)));

            double lo = 1e9, hi = -1e9, mean = 0;

            for (double v : db) { lo = std::min(lo, v); hi = std::max(hi, v); mean += v; }

            mean /= static_cast<double>(db.size());
            double var = 0;

            for (double v : db) var += (v - mean) * (v - mean);

            return std::array<double, 2> { std::sqrt(var / static_cast<double>(db.size())), hi - lo };
        };

        const PressureRun implOff = runPressure(knobFor(-0.5), pressureOnly(3, 0.0), tone), implOn = runPressure(knobFor(-0.5), pressureOnly(3, 1.0), tone);
        const PressureRun rupOff = runPressure(knobFor(0.7), pressureOnly(3, 0.0), tone), rupOn = runPressure(knobFor(0.7), pressureOnly(3, 1.0), tone);
        const auto iOff = sliceDb(implOff.l, 0), iOn = sliceDb(implOn.l, 0), rOff = sliceDb(rupOff.l, 0), rOn = sliceDb(rupOn.l, 0);
        std::snprintf(text, sizeof text,
            "27c. A 500 Hz sine at -12 dBFS, peak level in 100 ms slices over 28 s. Implosion at 50%%: movement %.2f dB RMS and %.2f dB peak to peak with the hook off, %.2f and %.2f with it at 1. Rupture at 70%% (clipped): %.2f and %.2f off, %.2f and %.2f on",
            iOff[0], iOff[1], iOn[0], iOn[1], rOff[0], rOff[1], rOn[0], rOn[1]);
        report(text, iOn[0] > iOff[0] + 0.1 && rOn[0] > rOff[0] + 0.1);
    }

    // 28. Hook 4, Combustion to Pressure: harder knees and a shorter release, at the same level.
    {
        const auto parameters = [&](double knob, double strength)
        {
            PressureEngine e;
            e.prepare(fs);
            e.setControls(pressureMapping(knob));
            e.setInfluences(pressureOnly(4, strength));

            for (int i = 0; i < 2 * static_cast<int>(second); ++i) { float l = 0.1f, r = 0.1f; e.processStereo(l, r); }

            return std::array<double, 4> { e.effectiveKneeDb(), e.effectiveReleaseSeconds() / pressureMapping(knob).comp.releaseSeconds, e.effectiveShaper().clipKneeDb, e.effectiveShaper().negativeScale };
        };

        const auto base = parameters(knobFor(-0.4), 0.0), one = parameters(knobFor(-0.4), 1.0), onePointFive = parameters(knobFor(-0.4), 1.5);
        const auto clipBase = parameters(knobFor(0.3), 0.0), clipOne = parameters(knobFor(0.3), 1.0);
        std::snprintf(text, sizeof text,
            "28a. Implosion at 40%%: compressor knee %.2f dB with no hook, %.2f at strength 1 and %.2f at 1.5 (want 12, 4.80 and 1.20). Release %.2f, %.2f and %.2f of its set time (want 1, 0.70 and 0.55). Rupture at 30%% clip knee %.2f dB without, %.2f dB with the hook at 1 (want a factor of 0.4), and the negative clip level scales by %.2f (want 0.80)",
            base[0], one[0], onePointFive[0], base[1], one[1], onePointFive[1], clipBase[2], clipOne[2], clipOne[3]);
        report(text, std::abs(base[0] - 12.0) < 1e-9 && std::abs(one[0] - 4.8) < 1e-6 && std::abs(onePointFive[0] - 1.2) < 1e-6
                  && base[1] == 1.0 && std::abs(one[1] - 0.7) < 1e-6 && std::abs(onePointFive[1] - 0.55) < 1e-6 && std::abs(clipOne[2] - 0.4 * clipBase[2]) < 1e-6 && std::abs(clipOne[3] - 0.8) < 1e-6);

        // The level at the reference is held. A 1 kHz sine, output RMS with and without the hook.
        const auto levelChange = [&](double knob, double levelDb)
        {
            const auto in = sine(1000.0, std::pow(10.0, levelDb / 20.0), 4 * second);
            const PressureRun off = runPressure(knob, pressureOnly(4, 0.0), in, 1, true, false), on = runPressure(knob, pressureOnly(4, 1.0), in, 1, true, false);
            return toDb(rmsOf(on.l, 2 * second, 4 * second) / rmsOf(off.l, 2 * second, 4 * second));
        };

        std::snprintf(text, sizeof text,
            "28b. Output level with the hook at 1 against off, 1 kHz sine at -20, -9.2 and -3 dBFS peak: Implosion at 40%% %+.2f, %+.2f, %+.2f dB; Simmer %+.2f, %+.2f, %+.2f dB (want the middle one within 0.3 dB; the others move as the knee changes the curve)",
            levelChange(knobFor(-0.4), -20), levelChange(knobFor(-0.4), -9.2), levelChange(knobFor(-0.4), -3),
            levelChange(0.5, -20), levelChange(0.5, -9.2), levelChange(0.5, -3));
        report(text, std::abs(levelChange(knobFor(-0.4), -9.2)) < 0.3 && std::abs(levelChange(0.5, -9.2)) < 0.3);

        // How long the gain reduction takes to recover after a loud passage.
        const auto recovery = [&](double knob, const PressureInfluences& h)
        {
            std::vector<double> in(5 * second);

            for (size_t i = 0; i < in.size(); ++i)
                in[i] = std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / fs) * (i < second ? std::pow(10.0, -3.0 / 20.0) : std::pow(10.0, -40.0 / 20.0));

            const PressureRun r = runPressure(knob, h, in, 1, true, false);
            const double depth = r.grDb[second - 1];

            for (size_t i = second; i < in.size(); ++i)
                if (r.grDb[i] > 0.37 * depth)
                    return 1000.0 * static_cast<double>(i - second) / fs;

            return 5000.0;
        };

        const double tOff = recovery(knobFor(-0.4), pressureOnly(4, 0.0)), tOn = recovery(knobFor(-0.4), pressureOnly(4, 1.0));
        std::snprintf(text, sizeof text, "28c. Gain reduction recovery to 37%% of its depth after a loud second, Implosion at 40%%: %.0f ms with the hook off, %.0f ms at 1 (ratio %.2f; want 0.6 to 0.85)", tOff, tOn, tOn / tOff);
        report(text, tOn / tOff > 0.6 && tOn / tOff < 0.85);
    }

    // 29 and 30. Hooks 7 and 8: what the detector hears.
    {
        const auto reduction = [&](double hz, double levelDb, const PressureInfluences& h)
        {
            const auto in = sine(hz, std::pow(10.0, levelDb / 20.0), 5 * second);
            const PressureRun r = runPressure(knobFor(-0.4), h, in, 1, true, false);
            return meanOf(r.grDb, 3 * second, 5 * second);
        };

        const double low = reduction(60, -6, {}), lowTop = reduction(60, -6, pressureOnly(7, 1.0)), lowTopHalf = reduction(60, -6, pressureOnly(7, 0.5));
        const double high = reduction(3000, -6, {}), highTop = reduction(3000, -6, pressureOnly(7, 1.0));
        std::snprintf(text, sizeof text,
            "29. Gain reduction with the compressor in Implosion at 40%%, sines at -6 dBFS. 60 Hz: %.2f dB with no hook, %.2f at strength 0.5 and %.2f at 1 (want the hook to take most of it away). 3 kHz: %.2f dB with no hook and %.2f at 1 (want within 0.5 dB)",
            low, lowTopHalf, lowTop, high, highTop);
        report(text, std::abs(lowTop) < 0.5 * std::abs(low) && std::abs(lowTopHalf) < std::abs(low) && std::abs(lowTopHalf) > std::abs(lowTop) && std::abs(highTop - high) < 0.5);

        const double lowQuiet = reduction(60, -14, {}), lowPump = reduction(60, -14, pressureOnly(8, 1.0)), lowPump15 = reduction(60, -14, pressureOnly(8, 1.5));
        const double highQuiet = reduction(3000, -14, {}), highPump = reduction(3000, -14, pressureOnly(8, 1.0));
        std::snprintf(text, sizeof text,
            "30a. Sines at -14 dBFS. 60 Hz: gain reduction %.2f dB with no hook, %.2f at strength 1 and %.2f at 1.5 (want the hook to add at least 3 dB). 3 kHz: %.2f dB with no hook and %.2f at 1 (want within 1 dB)",
            lowQuiet, lowPump, lowPump15, highQuiet, highPump);
        report(text, lowPump < lowQuiet - 3.0 && lowPump15 < lowPump && std::abs(highPump - highQuiet) < 1.0);

        const auto recovery = [&](const PressureInfluences& h)
        {
            std::vector<double> in(5 * second);

            for (size_t i = 0; i < in.size(); ++i)
                in[i] = std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / fs) * (i < second ? std::pow(10.0, -3.0 / 20.0) : std::pow(10.0, -40.0 / 20.0));

            const PressureRun r = runPressure(knobFor(-0.4), h, in, 1, true, false);
            const double depth = r.grDb[second - 1];

            for (size_t i = second; i < in.size(); ++i)
                if (r.grDb[i] > 0.37 * depth)
                    return 1000.0 * static_cast<double>(i - second) / fs;

            return 5000.0;
        };

        const double tOff = recovery({}), tOn = recovery(pressureOnly(8, 1.0));
        std::snprintf(text, sizeof text, "30b. Gain reduction recovery to 37%% of its depth after a loud second: %.0f ms with the hook off, %.0f ms at 1 (ratio %.2f; want 1.2 to 1.6)", tOff, tOn, tOn / tOff);
        report(text, tOn / tOff > 1.2 && tOn / tOff < 1.6);
    }

    // 31. Gliding a hook from 0 to 1.5 and back makes no click.
    {
        const size_t total = 4 * second;
        auto in = sine(60.0, 0.3, total);
        const auto tone = sine(1700.0, 0.06, total);

        for (size_t i = 0; i < total; ++i)
            in[i] += tone[i];

        const auto maxStep = [&](double knob, int hook, bool moving, double steadyStrength)
        {
            PressureEngine e;
            e.prepare(fs);
            e.setSeed(3);
            e.setControls(pressureMapping(knob));
            double last = 0, worst = 0;

            for (size_t i = 0; i < total; ++i)
            {
                if ((i & 31) == 0)
                {
                    const double t = static_cast<double>(i) / static_cast<double>(total);
                    e.setInfluences(pressureOnly(hook, moving ? 1.5 * std::sin(kPi * t) * std::sin(kPi * t) : steadyStrength));
                }

                float l = static_cast<float>(in[i]), r = l;
                e.processStereo(l, r);
                const double y = e.effectiveShaper()(l);

                if (i > second / 2)
                    worst = std::max(worst, std::abs(y - last));

                last = y;
            }

            return worst;
        };

        double worstRatio = 0;
        int worstHook = 0;
        double worstKnob = 0;

        for (int hook : { 3, 4, 7, 8 })
            for (double k : { knobFor(-0.8), knobFor(-0.3), 0.5, knobFor(0.3), knobFor(0.8) })
            {
                const double steady = std::max({ maxStep(k, hook, false, 0.0), maxStep(k, hook, false, 0.75), maxStep(k, hook, false, 1.5) });
                const double ratio = maxStep(k, hook, true, 0.0) / steady;

                if (ratio > worstRatio) { worstRatio = ratio; worstHook = hook; worstKnob = k; }
            }

        std::snprintf(text, sizeof text,
            "31. Strength swept 0 to 1.5 and back in 4 s, 60 Hz plus 1.7 kHz, five Pressure settings: the largest sample step is at most %.2f times the largest step of the same signal with the hook held at 0, 0.75 or 1.5 (hook %d, Pressure knob %.2f; want under 1.5)",
            worstRatio, worstHook, worstKnob);
        report(text, worstRatio < 1.5);
    }

    // 32. Stability: noise, silence and mono with all four hooks into Pressure at 1.5.
    {
        const auto loud = noise(15 * second, 0.4, 91);
        double worstRatio = 0;
        bool finite = true, silent = true, mono = true;

        for (double k : { 0.0, 0.1, 0.3, 0.45, 0.55, 0.7, 0.9, 1.0 })
        {
            const PressureRun off = runPressure(k, {}, loud), on = runPressure(k, { 1.5, 1.5, 1.5, 1.5 }, loud);

            for (size_t i = 0; i < loud.size(); ++i)
            {
                if (! std::isfinite(on.l[i]) || ! std::isfinite(on.r[i])) finite = false;
                if (on.l[i] != on.r[i]) mono = false;
            }

            worstRatio = std::max(worstRatio, peakOf(on.l, 0, on.l.size()) / std::max(1.0e-9, peakOf(off.l, 0, off.l.size())));

            const PressureRun z = runPressure(k, { 1.5, 1.5, 1.5, 1.5 }, std::vector<double>(2 * second, 0.0));

            for (size_t i = 0; i < z.l.size(); ++i)
                if (z.l[i] != 0.0 || z.r[i] != 0.0) silent = false;
        }

        std::snprintf(text, sizeof text,
            "32. All four hooks into Pressure at 1.5, eight Pressure settings, 15 s of noise at 0.4 RMS: finite %s, largest peak is %.2f times the peak without the hooks, mono stays mono %s, silence in gives exactly 0 %s",
            finite ? "yes" : "no", worstRatio, mono ? "yes" : "no", silent ? "yes" : "no");
        report(text, finite && mono && silent && worstRatio < 3.0);
    }

    // 33. How far each hook moves what Heat receives, at strength 1.
    {
        auto mixSig = sine(55.0, 0.35, 10 * second);
        const auto mid = sine(220.0, 0.15, 10 * second);
        const auto drums = noise(10 * second, 0.15, 95);

        for (size_t i = 0; i < mixSig.size(); ++i)
        {
            const double since = static_cast<double>(i % static_cast<size_t>(0.3 * fs)) / fs;
            mixSig[i] += mid[i] + 0.3 * drums[i] + 3.0 * drums[i] * std::exp(-since / 0.03);
        }

        std::printf("33. How far each hook moves what Heat receives at strength 1 (RMS of the difference against the output without it, relative to that output), a bass, mid tone and drum pattern at about -9 dBFS RMS, in dB:\n");
        bool allMove = true;

        for (double k : { knobFor(-0.8), knobFor(-0.3), 0.5, knobFor(0.3), knobFor(0.8) })
        {
            const PressureRun base = runPressure(k, {}, mixSig);
            std::printf("    Pressure %+4.0f%%:", 100.0 * (2.0 * k - 1.0));

            for (int hook : { 3, 4, 7, 8 })
            {
                const PressureRun on = runPressure(k, pressureOnly(hook, 1.0), mixSig);
                std::vector<double> diff(mixSig.size());

                for (size_t i = 0; i < diff.size(); ++i)
                    diff[i] = on.l[i] - base.l[i];

                const double rel = toDb(rmsOf(diff, 2 * second, diff.size()) / rmsOf(base.l, 2 * second, diff.size()));
                std::printf("  hook %d %6.1f", hook, rel);

                // Hooks 7 and 8 change what the detector hears. At hard Rupture the compressor is nearly 1 to 1 and the
                // hooks are level matched, so they have almost nothing to act on there, by design.
                const bool hardRupture = k > 0.85;

                if (rel < -45.0 && ! ((hook == 7 || hook == 8) && hardRupture))
                    allMove = false;
            }

            std::printf("\n");
        }

        report("33. Every hook into Pressure changes the sound audibly at strength 1 (above -45 dB) at every Pressure setting, except hooks 7 and 8 at hard Rupture, where the compressor is nearly off", allMove);
    }

    // 34. Cost of Pressure alone with and without the four hooks.
    {
        const auto in = noise(30 * second, 0.2, 97);
        const auto time = [&](const PressureInfluences& hk)
        {
            PressureEngine e;
            e.prepare(fs);
            e.setControls(pressureMapping(knobFor(0.8)));
            e.setInfluences(hk);
            const auto start = std::chrono::steady_clock::now();
            double sink = 0;

            for (size_t i = 0; i < in.size(); ++i)
            {
                float l = static_cast<float>(in[i]), r = l;
                e.processStereo(l, r);
                sink += e.effectiveShaper()(l);
            }

            return std::array<double, 2> { 100.0 * std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / 30.0, sink };
        };

        const auto base = time({}), hooks = time({ 1.0, 1.0, 1.0, 1.0 });
        std::snprintf(text, sizeof text, "34. Cost of Pressure alone at 80%% Rupture, per stereo instance: %.2f%% of one core without the hooks, %.2f%% with all four at 1", base[0], hooks[0]);
        report(text, hooks[0] < 10.0);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
