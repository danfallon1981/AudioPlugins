#include "../../Source/Age.h"
#include "../../Source/Dust.h"
#include "../../Source/Echo.h"
#include "../../Source/Influence.h"
#include "../../Source/Tremor.h"
#include "../../Source/Wander.h"
#include <algorithm>
#include <complex>
#include <cstdio>
#include <vector>

using namespace driftloom;

static int fails = 0;
static const double pi = 3.14159265358979323846;
static const double fs = 48000.0;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

static bool w0Same(const std::vector<double>& a, const std::vector<double>& b) { return a == b; }

static double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

static std::array<double, 6> knobs(double wander, double age, double dust, double tremor, double echo, double pace)
{
    return { wander, age, dust, tremor, echo, pace };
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

static double toneAmplitude(const std::vector<float>& x, long from, long length, double hz)
{
    std::complex<double> sum(0, 0);

    for (long n = 0; n < length; ++n)
        sum += static_cast<double>(x[static_cast<size_t>(from + n)])
             * std::polar(1.0, -2.0 * pi * hz * static_cast<double>(n) / fs);

    return 2.0 * std::abs(sum) / static_cast<double>(length);
}

//==============================================================================
int main()
{
    char text[2400];

    //==========================================================================
    // The matrix itself.

    // 1. The table of twelve relationships is the one in the concepts document.
    {
        struct Row { Control primary; bool positive; Control source; };
        const Row expected[12] = {
            { Control::Wander, false, Control::Tremor }, { Control::Wander, true, Control::Age },
            { Control::Age, false, Control::Wander },    { Control::Age, true, Control::Dust },
            { Control::Dust, false, Control::Age },      { Control::Dust, true, Control::Pace },
            { Control::Tremor, false, Control::Wander }, { Control::Tremor, true, Control::Echo },
            { Control::Echo, false, Control::Tremor },   { Control::Echo, true, Control::Pace },
            { Control::Pace, false, Control::Echo },     { Control::Pace, true, Control::Dust } };

        bool ok = true;

        for (size_t i = 0; i < 12; ++i)
            ok = ok && relationshipTable[i].primary == expected[i].primary
                    && relationshipTable[i].positiveSide == expected[i].positive
                    && relationshipTable[i].source == expected[i].source;

        // Every control is the source for two others, and the links form one closed loop.
        int asSource[6] {};

        for (const auto& r : relationshipTable)
            ++asSource[static_cast<int>(r.source)];

        for (int c = 0; c < 6; ++c)
            ok = ok && asSource[c] == 2;

        report("1. The twelve relationships match the concepts document, and every control is a source twice", ok);
    }

    // 2. Zero rules: a source at 12 o'clock, a primary at 12 o'clock, or the wrong side, all give exactly 0.
    {
        bool ok = true;

        for (size_t r = 0; r < relationshipTable.size(); ++r)
        {
            const auto& info = relationshipTable[r];
            const size_t p = static_cast<size_t>(info.primary), s = static_cast<size_t>(info.source);

            auto k = knobs(0, 0, 0, 0, 0, 0);
            k[p] = info.positiveSide ? 0.7 : -0.7;
            k[s] = 0.7;
            const double on = computeInfluences(k)[r];

            auto sourceCentre = k;
            sourceCentre[s] = 0.0;

            auto primaryCentre = k;
            primaryCentre[p] = 0.0;

            auto wrongSide = k;
            wrongSide[p] = -k[p];

            ok = ok && on != 0.0 && computeInfluences(sourceCentre)[r] == 0.0
                    && computeInfluences(primaryCentre)[r] == 0.0 && computeInfluences(wrongSide)[r] == 0.0;
        }

        // All controls at 12 o'clock: everything is zero.
        for (double v : computeInfluences(knobs(0, 0, 0, 0, 0, 0)))
            ok = ok && v == 0.0;

        report("2. A source at 12 o'clock, a primary at 12 o'clock, or the primary turned the other way gives exactly 0, for all twelve", ok);
    }

    // 3. Strength: 1 when both are at 80% of turn, 0.1296 at 45%, capped at 1.5, sign of the source.
    {
        auto at = [&](double primary, double source)
        {
            auto k = knobs(0, 0, 0, 0, 0, 0);
            k[static_cast<size_t>(Control::Wander)] = primary;      // WanderNegFromTremor needs Wander negative
            k[static_cast<size_t>(Control::Tremor)] = source;
            return computeInfluences(k)[WanderNegFromTremor];
        };

        double knob45 = 0.0;

        for (double lo = 0.0, hi = 1.0; ; )
        {
            knob45 = 0.5 * (lo + hi);
            (effectTravel(knob45) < 0.6 ? lo : hi) = knob45;

            if (hi - lo < 1e-12)
                break;
        }

        const double both80 = at(-0.8, 0.8), both80Neg = at(-0.8, -0.8), both45 = at(-knob45, knob45), both100 = at(-1.0, 1.0), mixed = at(-0.8, 0.45);

        std::snprintf(text, sizeof text,
            "3. Strength with both at 80%%: %+.4f (want +1), source negative %+.4f (want -1), both at 45%%: %.4f (want 0.1296), both at 100%%: %.2f (want 1.50, capped from 2.44), 80%% and 45%%: %.4f (want %.4f)",
            both80, both80Neg, both45, both100, mixed, std::pow(effectTravel(0.45), 2.0));
        report(text, std::abs(both80 - 1.0) < 1e-9 && std::abs(both80Neg + 1.0) < 1e-9 && std::abs(both45 - 0.1296) < 1e-6
                     && std::abs(both100 - 1.5) < 1e-12 && std::abs(mixed - std::pow(effectTravel(0.45), 2.0)) < 1e-9);
    }

    // 4. No chains: a relationship depends on its own two knobs and on nothing else.
    {
        bool ok = true;

        for (size_t r = 0; r < relationshipTable.size(); ++r)
        {
            const auto& info = relationshipTable[r];
            const size_t p = static_cast<size_t>(info.primary), s = static_cast<size_t>(info.source);

            auto k = knobs(0.3, -0.4, 0.5, -0.6, 0.7, -0.2);
            k[p] = info.positiveSide ? 0.6 : -0.6;
            k[s] = 0.5;
            const double base = computeInfluences(k)[r];

            for (size_t other = 0; other < 6; ++other)
            {
                if (other == p || other == s)
                    continue;

                auto changed = k;
                changed[other] = -changed[other] + 0.1;
                ok = ok && computeInfluences(changed)[r] == base;
            }
        }

        report("4. Each relationship is unchanged when any of the other four controls moves", ok);
    }

    // 5. Smooth: no jumps as either knob sweeps through its whole range.
    {
        double worst = 0;

        for (size_t r = 0; r < relationshipTable.size(); ++r)
        {
            const auto& info = relationshipTable[r];
            const size_t p = static_cast<size_t>(info.primary), s = static_cast<size_t>(info.source);

            for (int sweep = 0; sweep < 2; ++sweep)
            {
                auto k = knobs(0, 0, 0, 0, 0, 0);
                k[p] = info.positiveSide ? 0.8 : -0.8;
                k[s] = 0.8;

                double last = 0;

                for (double v = -1.0; v <= 1.0; v += 0.001)
                {
                    (sweep == 0 ? k[p] : k[s]) = v;
                    const double now = computeInfluences(k)[r];

                    if (v > -0.999)
                        worst = std::max(worst, std::abs(now - last));

                    last = now;
                }
            }
        }

        std::snprintf(text, sizeof text, "5. Largest change of any relationship per 0.001 of knob turn: %.4f (want under 0.01)", worst);
        report(text, worst < 0.01);
    }

    //==========================================================================
    // The hooks. Each does exactly nothing at 0, and something small and measurable otherwise.

    // 6. WANDER negative from TREMOR: stick-slip jerks in Wander's speed.
    {
        const auto run = [&](double n, double seconds, std::vector<double>* sticks, double* meanPitch)
        {
            WanderMotion m;
            m.prepare(fs, 41);
            m.setKnob(-0.8);
            m.setStickSlip(n);
            m.reset(41);

            std::vector<double> offsets;
            double sum = 0;
            const long steps = static_cast<long>(seconds / m.stepDuration());

            for (long i = 0; i < steps; ++i)
            {
                offsets.push_back(m.step());
                sum += m.lastPitchCents();

                if (sticks)
                    sticks->push_back(m.stickCentsNow());
            }

            if (meanPitch)
                *meanPitch = sum / static_cast<double>(steps);

            return offsets;
        };

        const auto zeroA = run(0.0, 30.0, nullptr, nullptr);
        WanderMotion plain;
        plain.prepare(fs, 41);
        plain.setKnob(-0.8);
        plain.reset(41);
        std::vector<double> baseline;

        for (long i = 0; i < static_cast<long>(30.0 / plain.stepDuration()); ++i)
            baseline.push_back(plain.step());

        // Count jerks: the contribution rising above 0.3 cents, groups separated by at least 60 ms.
        const auto count = [&](double n, double amplitudeTypical, double* median)
        {
            (void) amplitudeTypical;

            std::vector<double> sticks;
            double mean = 0;
            run(n, 300.0, &sticks, &mean);

            std::vector<double> peaks;
            const long gap = static_cast<long>(0.060 / (32.0 / fs));
            long last = -gap - 1;

            for (size_t i = 0; i < sticks.size(); ++i)
            {
                if (std::abs(sticks[i]) > 0.3)
                {
                    if (static_cast<long>(i) - last > gap)
                        peaks.push_back(0.0);

                    peaks.back() = std::max(peaks.back(), std::abs(sticks[i]));
                    last = static_cast<long>(i);
                }
            }

            std::sort(peaks.begin(), peaks.end());
            *median = peaks.empty() ? 0.0 : peaks[peaks.size() / 2];
            return std::make_pair(static_cast<double>(peaks.size()) / 300.0, mean);
        };

        double medianLively = 0, medianSlow = 0, medianHalf = 0;
        const auto lively = count(1.0, 1.2, &medianLively);
        const auto slow = count(-1.0, 3.0, &medianSlow);
        const auto half = count(0.5, 1.2, &medianHalf);

        std::snprintf(text, sizeof text,
            "6. Stick-slip, from Tremor: at 0 the movement is bit for bit unchanged %d. Positive: %.2f jerks per second (want 1.5 to 3.2: 3 are made, and ones within about 130 ms run together), typical size %.2f cents (want 0.5 to 1.6). Negative: %.2f per second (want 0.4 to 1.1: 0.8 are made), size %.2f cents (want 1.5 to 4.0). Half strength: %.2f per second (want about half of lively). Mean pitch %+.3f and %+.3f cents (want under 0.2)",
            zeroA == baseline, lively.first, medianLively, slow.first, medianSlow, half.first, lively.second, slow.second);
        report(text, zeroA == baseline && lively.first > 1.5 && lively.first < 3.2 && medianLively > 0.5 && medianLively < 1.6
                     && slow.first > 0.4 && slow.first < 1.1 && medianSlow > 1.5 && medianSlow < 4.0
                     && half.first < 0.75 * lively.first && std::abs(lively.second) < 0.2 && std::abs(slow.second) < 0.2);
    }

    // 7. WANDER positive from AGE: the tone follows the speed.
    {
        const auto render = [&](double n, long samples, std::vector<float>* out, double* correlation, double* lowest, double* highest)
        {
            WanderEngine e;
            e.prepare(fs, 7);
            e.setKnob(0.8);
            e.setToneFollowsSpeed(n);
            e.reset(7);

            Rng rng(3);
            double sumXY = 0, sumX = 0, sumY = 0, sumXX = 0, sumYY = 0, count = 0;
            *lowest = 1e9;
            *highest = 0;

            for (long i = 0; i < samples; ++i)
            {
                float l = static_cast<float>(0.1 * rng.gaussian()), r = l;
                e.processStereo(l, r);

                if (out)
                    out->push_back(l);

                if (i % 32 == 0 && i > 48000)
                {
                    const double x = e.modulation().lastPitchCents(), y = e.toneCutoffHz();
                    sumX += x; sumY += y; sumXY += x * y; sumXX += x * x; sumYY += y * y; ++count;
                    *lowest = std::min(*lowest, y);
                    *highest = std::max(*highest, y);
                }
            }

            const double cov = sumXY / count - (sumX / count) * (sumY / count);
            *correlation = cov / std::sqrt((sumXX / count - (sumX / count) * (sumX / count)) * (sumYY / count - (sumY / count) * (sumY / count)) + 1e-30);
        };

        const long n = static_cast<long>(60 * fs);
        std::vector<float> off, on, plain;
        double cOff, loOff, hiOff, cOn, loOn, hiOn, cNeg, loNeg, hiNeg, cPlain, loPlain, hiPlain;

        render(0.0, n, &off, &cOff, &loOff, &hiOff);
        render(1.0, n, &on, &cOn, &loOn, &hiOn);
        std::vector<float> neg;
        render(-1.0, n, &neg, &cNeg, &loNeg, &hiNeg);

        // Reference with no influence call at all.
        {
            WanderEngine e;
            e.prepare(fs, 7);
            e.setKnob(0.8);
            e.reset(7);
            Rng rng(3);

            for (long i = 0; i < n; ++i)
            {
                float l = static_cast<float>(0.1 * rng.gaussian()), r = l;
                e.processStereo(l, r);
                plain.push_back(l);
            }
        }

        (void) cPlain; (void) loPlain; (void) hiPlain;

        const auto highShare = [&](const std::vector<float>& x)
        {
            double total = 0, diff = 0;

            for (size_t i = 100000; i + 1 < x.size(); ++i)
            {
                total += static_cast<double>(x[i]) * x[i];
                diff += (static_cast<double>(x[i + 1]) - x[i]) * (static_cast<double>(x[i + 1]) - x[i]);
            }

            return diff / total;
        };

        const double reduction = 1.0 - highShare(on) / highShare(off);

        std::snprintf(text, sizeof text,
            "7. Tone follows speed, from Age: at 0 the output is bit for bit unchanged %d. At +1 the cutoff swings %.0f to %.0f Hz (want inside 8000 to 10000) and follows the pitch with correlation %+.2f (want over 0.8); at -1 correlation %+.2f (want under -0.8). The top of the spectrum falls by %.0f%% (want 3 to 40%%)",
            off == plain, loOn, hiOn, cOn, cNeg, reduction * 100.0);
        report(text, off == plain && loOn > 7999.0 && hiOn < 10001.0 && cOn > 0.8 && cNeg < -0.8 && reduction > 0.03 && reduction < 0.40);
    }

    // 8. AGE negative from WANDER: a tiny independent pitch drift on each side.
    {
        const auto measure = [&](double n, double seconds, double* leftRms, double* rightRms, double* diffRms, double* worst, double* worstDelay, bool* identical)
        {
            WanderEngine e;
            e.prepare(fs, 11);
            e.setKnob(0.0);
            e.setMotionScale(0.0);        // Wander's own movement stopped: only the drift moves anything
            e.setChannelDrift(n);
            e.reset(11);

            Demod dl(fs, 1000.0), dr(fs, 1000.0);
            const double w0 = 2.0 * pi * 1000.0 / fs;
            std::complex<double> pl(1, 0), pr(1, 0);
            double sl = 0, sr = 0, sd = 0;
            long count = 0;
            *worst = 0;
            *worstDelay = 0;
            *identical = true;

            for (long i = 0; i < static_cast<long>(seconds * fs); ++i)
            {
                float l = 0.5f * static_cast<float>(std::sin(w0 * static_cast<double>(i))), r = l;
                e.processStereo(l, r);
                dl.push(l, i);
                dr.push(r, i);
                *identical = *identical && l == r;

                if (i % 48 == 0)
                {
                    if (i > static_cast<long>(10 * fs))
                    {
                        const double cl = 1200.0 * std::log2((1000.0 + std::arg(dl.out * std::conj(pl)) / (2.0 * pi * 0.001)) / 1000.0);
                        const double cr = 1200.0 * std::log2((1000.0 + std::arg(dr.out * std::conj(pr)) / (2.0 * pi * 0.001)) / 1000.0);
                        sl += cl * cl; sr += cr * cr; sd += (cl - cr) * (cl - cr); ++count;
                        *worst = std::max({ *worst, std::abs(cl), std::abs(cr) });
                    }

                    pl = dl.out;
                    pr = dr.out;
                }

                *worstDelay = std::max({ *worstDelay, std::abs(e.channelDriftSeconds(0)), std::abs(e.channelDriftSeconds(1)) });
            }

            *leftRms = std::sqrt(sl / static_cast<double>(count));
            *rightRms = std::sqrt(sr / static_cast<double>(count));
            *diffRms = std::sqrt(sd / static_cast<double>(count));
        };

        double l0, r0, d0, w0, wd0, l1, r1, d1, w1, wd1, ln, rn, dn, wn, wdn;
        bool same0, same1, samen;

        measure(0.0, 40, &l0, &r0, &d0, &w0, &wd0, &same0);
        measure(1.0, 300, &l1, &r1, &d1, &w1, &wd1, &same1);
        measure(-1.0, 300, &ln, &rn, &dn, &wn, &wdn, &samen);

        std::snprintf(text, sizeof text,
            "8. Channel drift, from Wander: at 0 both sides are bit for bit equal %d. At +1 each side's pitch moves %.2f and %.2f cents RMS (largest %.2f, want under 1.0), the two differ by %.2f cents RMS (want 0.1 to 0.8), delay difference at most %.3f ms (want under 0.3). At -1 (slower) %.2f cents RMS, differing by %.2f (want smaller than at +1)",
            same0, l1, r1, w1, d1, wd1 * 1000.0, ln, dn);
        (void) l0; (void) r0; (void) d0; (void) w0; (void) wd0; (void) same1; (void) samen; (void) rn; (void) wn; (void) wdn;
        report(text, same0 && std::max(w1, wn) < 1.0 && d1 > 0.1 && d1 < 0.8 && wd1 < 0.0003 && dn < d1);
    }

    // 9. AGE positive from DUST: the saturation drive picks up a little noise.
    {
        const auto run = [&](double n, std::vector<float>* out, std::vector<double>* scales)
        {
            AgeEngine e;
            e.prepare(fs, 13);
            e.setKnob(0.8);
            e.setNoiseInfluence(n);
            e.reset(13);

            for (long i = 0; i < static_cast<long>(30 * fs); ++i)
            {
                float l = 0.5f * static_cast<float>(std::sin(2.0 * pi * 1000.0 * static_cast<double>(i) / fs)), r = l;
                e.processStereo(l, r);
                out->push_back(l);

                if (i % 480 == 0 && scales)
                    scales->push_back(e.driveScaleNow());
            }
        };

        std::vector<float> off, on, spiky, plain;
        std::vector<double> scalesOn, scalesSpiky;
        run(0.0, &off, nullptr);
        run(1.0, &on, &scalesOn);
        run(-1.0, &spiky, &scalesSpiky);

        {
            AgeEngine e;
            e.prepare(fs, 13);
            e.setKnob(0.8);
            e.reset(13);

            for (long i = 0; i < static_cast<long>(30 * fs); ++i)
            {
                float l = 0.5f * static_cast<float>(std::sin(2.0 * pi * 1000.0 * static_cast<double>(i) / fs)), r = l;
                e.processStereo(l, r);
                plain.push_back(l);
            }
        }

        const auto spread = [&](const std::vector<float>& x)
        {
            // Third harmonic over 100 ms windows (100 whole cycles), in dB. How much it moves.
            std::vector<double> levels;

            for (long start = 48000; start + 4800 <= static_cast<long>(x.size()); start += 4800)
                levels.push_back(db(toneAmplitude(x, start, 4800, 3000) / toneAmplitude(x, start, 4800, 1000)));

            double mean = 0, sq = 0;

            for (double v : levels)
                mean += v;

            mean /= static_cast<double>(levels.size());

            for (double v : levels)
                sq += (v - mean) * (v - mean);

            return std::sqrt(sq / static_cast<double>(levels.size()));
        };

        double rms = 0, top = 0;

        for (double v : scalesOn)
            rms += (v - 1.0) * (v - 1.0);

        rms = std::sqrt(rms / static_cast<double>(scalesOn.size()));

        for (double v : scalesSpiky)
            top = std::max(top, v);

        std::snprintf(text, sizeof text,
            "9. Drive noise, from Dust: at 0 the output is bit for bit unchanged %d. Smooth (+1): the drive moves %.3f RMS (want 0.05 to 0.11), and the third harmonic moves %.2f dB against %.3f dB with it off (want over 0.15 and under 0.02). Crackle (-1): drive jumps up to %.2f times (want 1.2 to 1.9), harmonic moves %.2f dB",
            off == plain, rms, spread(on), spread(off), top, spread(spiky));
        report(text, off == plain && rms > 0.05 && rms < 0.11 && spread(on) > 0.15 && spread(off) < 0.02 && top > 1.2 && top < 1.9);
    }

    // 10. DUST negative from AGE: ticks follow Age's brightness.
    {
        const auto brightness = [&](double n, bool plainCall, std::vector<float>* out)
        {
            DustEngine e;
            e.prepare(fs, 17);
            e.setKnob(-0.8);
            e.setHissEnabled(false);

            if (! plainCall)
                e.setBrightnessInfluence(n);

            e.reset(17);

            double total = 0, diff = 0;
            float last = 0;

            for (long i = 0; i < static_cast<long>(240 * fs); ++i)
            {
                const float x = 0.05f * static_cast<float>(std::sin(0.13 * static_cast<double>(i)));
                float l = x, r = x;
                e.processStereo(l, r);
                const float d = l - x;

                if (out)
                    out->push_back(d);

                total += static_cast<double>(d) * d;
                diff += (static_cast<double>(d) - last) * (static_cast<double>(d) - last);
                last = d;
            }

            return diff / total;
        };

        std::vector<float> zero, plain;
        const double atZero = brightness(0.0, false, &zero), atPlain = brightness(0.0, true, &plain);
        const double bright = brightness(1.0, false, nullptr), dull = brightness(-1.0, false, nullptr);

        std::snprintf(text, sizeof text,
            "10. Tick brightness, from Age: at 0 the dust is bit for bit unchanged %d. Top of the spectrum, as a share of the ticks: %.3f dull (-1), %.3f at 0, %.3f bright (+1) (want dull under 0.65 of centre, bright over 1.5 times it)",
            zero == plain, dull, atZero, bright);
        report(text, zero == plain && atZero == atPlain && dull < 0.65 * atZero && bright > 1.5 * atZero);
    }

    // 11. TREMOR negative from WANDER: the timing follows the slow part of Wander's speed.
    {
        const auto frames = [&](double n, bool fast, std::vector<double>* delays, double* steepest, std::vector<double>* cents)
        {
            TremorMotion m;
            m.prepare(fs, 19);
            m.setKnob(-0.8);
            m.setWanderInfluence(n);
            m.reset(19);

            double last = 0;
            *steepest = 0;
            const double dt = m.stepDuration();

            for (long i = 0; i < static_cast<long>(120.0 / dt); ++i)
            {
                const double t = static_cast<double>(i) * dt;
                const double c = fast ? (std::fmod(t * 5.0, 1.0) < 0.5 ? 15.0 : -15.0) : 8.0 * std::sin(2.0 * pi * 0.2 * t);
                const TremorFrame f = m.step(0.0, c);

                delays->push_back(f.delayL);

                if (cents)
                    cents->push_back(c);

                *steepest = std::max(*steepest, std::abs(f.delayL - last) / dt);
                last = f.delayL;
            }
        };

        std::vector<double> off, on, neg, c1, c2, c3, plain, fastOn;
        double s0, s1, sn, sf;
        frames(0.0, false, &off, &s0, &c1);
        frames(1.0, false, &on, &s1, &c2);
        frames(-1.0, false, &neg, &sn, &c3);
        frames(1.5, true, &fastOn, &sf, nullptr);

        {
            TremorMotion m;
            m.prepare(fs, 19);
            m.setKnob(-0.8);
            m.reset(19);

            for (long i = 0; i < static_cast<long>(120.0 / m.stepDuration()); ++i)
                plain.push_back(m.step(0.0, 8.0 * std::sin(2.0 * pi * 0.2 * static_cast<double>(i) * m.stepDuration())).delayL);
        }

        const auto correlate = [&](const std::vector<double>& with, const std::vector<double>& without, const std::vector<double>& cents, double* amplitude)
        {
            double sXY = 0, sXX = 0, sYY = 0, peak = 0;

            for (size_t i = 20000; i < with.size(); ++i)
            {
                const double d = with[i] - without[i];
                sXY += d * cents[i];
                sXX += d * d;
                sYY += cents[i] * cents[i];
                peak = std::max(peak, std::abs(d));
            }

            *amplitude = peak;
            return sXY / std::sqrt(sXX * sYY + 1e-300);
        };

        double aPos, aNeg;
        const double corrPos = correlate(on, off, c2, &aPos), corrNeg = correlate(neg, off, c3, &aNeg);

        std::snprintf(text, sizeof text,
            "11. Timing follows Wander, from Tremor: at 0 the timing is bit for bit unchanged %d. At +1 the added timing correlates %+.2f with Wander's pitch (want over 0.9) at up to %.0f microseconds (want 50 to 130); at -1 %+.2f (want under -0.9). With 1.5 of influence and a square-wave pitch of 15 cents at 5 Hz the steepest delay slope is %.4f%% (limit 0.0500%%)",
            off == plain, corrPos, aPos * 1e6, corrNeg, sf * 100.0);
        report(text, off == plain && corrPos > 0.9 && aPos > 50e-6 && aPos < 130e-6 && corrNeg < -0.9 && sf <= tremorMaxSlope * (1.0 + 1e-9));
        (void) s0; (void) s1; (void) sn; (void) aNeg;
    }

    // 12. TREMOR positive from ECHO: stereo flutter on the echo return.
    {
        const auto sample = [&](double n, std::vector<double>* left, std::vector<double>* right)
        {
            EchoEngine e;
            e.prepare(fs, 23);
            e.setKnob(0.8);
            e.setFlutterInfluence(n);
            e.reset(23);

            for (long i = 0; i < static_cast<long>(180 * fs); ++i)
            {
                float l = 0, r = 0;
                e.processStereo(l, r, 0.0);

                if (i % 480 == 0)
                {
                    left->push_back(e.flutterGainNow(0));
                    right->push_back(e.flutterGainNow(1));
                }
            }
        };

        std::vector<double> l1, r1, ln, rn, l0, r0;
        sample(1.0, &l1, &r1);
        sample(-1.0, &ln, &rn);
        sample(0.0, &l0, &r0);

        const auto rms = [&](const std::vector<double>& x)
        {
            double s = 0;

            for (double v : x)
                s += (v - 1.0) * (v - 1.0);

            return std::sqrt(s / static_cast<double>(x.size()));
        };

        const auto rate = [&](const std::vector<double>& x)
        {
            double s = 0;

            for (size_t i = 1; i < x.size(); ++i)
                s += (x[i] - x[i - 1]) * (x[i] - x[i - 1]);

            return std::sqrt(s / static_cast<double>(x.size()));
        };

        double sXY = 0, sXX = 0, sYY = 0;

        for (size_t i = 0; i < l1.size(); ++i)
        {
            sXY += (l1[i] - 1.0) * (r1[i] - 1.0);
            sXX += (l1[i] - 1.0) * (l1[i] - 1.0);
            sYY += (r1[i] - 1.0) * (r1[i] - 1.0);
        }

        const double rho = sXY / std::sqrt(sXX * sYY);
        bool exactlyOne = true;

        for (double v : l0)
            exactlyOne = exactlyOne && v == 1.0;

        for (double v : r0)
            exactlyOne = exactlyOne && v == 1.0;

        std::snprintf(text, sizeof text,
            "12. Echo flutter, for Tremor: at 0 the gain is exactly 1 %d. At +1 it moves %.3f RMS (%.2f dB, want 0.09 to 0.15) with the two sides correlated %+.2f (want under 0.15 in size). Quick when negative: the change per second is %.2f times that of positive (want over 1.8)",
            exactlyOne, rms(l1), 20.0 * std::log10(1.0 + rms(l1)), rho, rate(ln) / rate(l1));
        report(text, exactlyOne && rms(l1) > 0.09 && rms(l1) < 0.15 && std::abs(rho) < 0.15 && rate(ln) / rate(l1) > 1.8);
    }

    // 13. ECHO negative from TREMOR: jitter and a left/right offset in the delay.
    {
        const auto run = [&](double n, bool plainCall, double* difference, double* jitterRms, double* steepest, std::vector<float>* outL, std::vector<float>* outR)
        {
            EchoEngine e;
            e.prepare(fs, 29);
            e.setKnob(-0.8);

            if (! plainCall)
                e.setJitterInfluence(n);

            e.reset(29);

            double diffSum = 0, sq = 0, last = 0;
            long count = 0;
            *steepest = 0;

            for (long i = 0; i < static_cast<long>(120 * fs); ++i)
            {
                float l = i == 5000 ? 1.0f : 0.0f, r = l;
                e.processStereo(l, r, 0.0);

                if (outL && i < 20000)
                {
                    outL->push_back(l);
                    outR->push_back(r);
                }

                const double a = e.jitterSecondsNow(0), b = e.jitterSecondsNow(1);

                if (i > static_cast<long>(10 * fs))
                {
                    diffSum += a - b;
                    sq += (a - 0.05e-3 * std::abs(n)) * (a - 0.05e-3 * std::abs(n));
                    ++count;
                    *steepest = std::max(*steepest, std::abs(a - last) * fs);
                }

                last = a;
            }

            *difference = diffSum / static_cast<double>(count);
            *jitterRms = std::sqrt(sq / static_cast<double>(count));
        };

        double d0, j0, s0, d1, j1, s1, dn, jn, sn, dp, jp, sp;
        std::vector<float> l0, r0, lp, rp, l1, r1;
        run(0.0, false, &d0, &j0, &s0, &l0, &r0);
        run(0.0, true, &dp, &jp, &sp, &lp, &rp);
        run(1.0, false, &d1, &j1, &s1, &l1, &r1);
        run(-1.0, false, &dn, &jn, &sn, nullptr, nullptr);

        // Where the first reflection lands on each side: the centre of the impulse response around
        // 6 ms after the click (288 samples), before the extra taps and repeats arrive.
        const auto reflection = [&](const std::vector<float>& x)
        {
            double num = 0, den = 0;

            for (size_t i = 5000 + 250; i < 5000 + 330; ++i)
            {
                num += static_cast<double>(x[i]) * static_cast<double>(i);
                den += static_cast<double>(x[i]);
            }

            return num / den;
        };

        const double leftEarly = reflection(l1) - reflection(r1);

        std::snprintf(text, sizeof text,
            "13. Echo jitter and offset, for Tremor: at 0 the output is bit for bit unchanged %d. At +1 the left delay is %.3f ms longer than the right (want 0.10 within 0.01), the first reflections land %.3f ms apart in an impulse (want about 0.10), jitter %.4f ms RMS (want 0.008 to 0.025), steepest delay movement %.3f samples per sample (want under 0.003, so under 0.3%% of speed). At -1 (slower) the offset is %.3f ms",
            l0 == lp && r0 == rp, d1 * 1000.0, leftEarly / fs * 1000.0, j1 * 1000.0, s1, dn * 1000.0);
        report(text, l0 == lp && r0 == rp && std::abs(d1 - 0.1e-3) < 0.01e-3 && std::abs(leftEarly / fs - 0.1e-3) < 0.03e-3
                     && j1 > 0.008e-3 && j1 < 0.025e-3 && s1 < 0.003);
        (void) d0; (void) j0; (void) s0; (void) jn; (void) sn; (void) dp; (void) jp; (void) sp; (void) sn;
    }

    //==========================================================================
    // The four relationships that involve Pace.

    // 14. DUST positive from PACE: the hiss breathes.
    {
        struct Breath { double rms, peak; long crossings; double outputDb; };

        const auto run = [&](double n, bool plainCall, std::vector<float>* out)
        {
            DustEngine e;
            e.prepare(fs, 23);
            e.setKnob(0.8);

            if (! plainCall)
                e.setPaceInfluence(n);

            e.reset(23);

            Breath b { 0, 0, 0, 0 };
            double sq = 0, outSq = 0, prev = 0;
            long count = 0, outCount = 0;
            const long total = static_cast<long>(600 * fs), skip = static_cast<long>(20 * fs);

            for (long i = 0; i < total; ++i)
            {
                const float x = 0.05f * static_cast<float>(std::sin(0.13 * static_cast<double>(i)));
                float l = x, r = x;
                e.processStereo(l, r);

                if (out && i < skip)
                    out->push_back(l - x);

                if (i >= skip)
                {
                    outSq += static_cast<double>(l - x) * (l - x);
                    ++outCount;
                }

                if (i >= skip && i % 32 == 0)
                {
                    const double v = e.breathDbNow();
                    sq += v * v;
                    b.peak = std::max(b.peak, std::abs(v));
                    b.crossings += (prev * v < 0.0) ? 1 : 0;
                    prev = v;
                    ++count;
                }
            }

            b.rms = std::sqrt(sq / static_cast<double>(std::max(1L, count)));
            b.outputDb = db(std::sqrt(outSq / static_cast<double>(outCount)));
            return b;
        };

        std::vector<float> zero, plain;
        const Breath b0 = run(0.0, false, &zero), bPlain = run(0.0, true, &plain);
        const Breath fwd = run(1.0, false, nullptr), lay = run(-1.0, false, nullptr), big = run(1.5, false, nullptr);

        std::snprintf(text, sizeof text,
            "14. Hiss breathing, for Pace: at 0 the dust is bit for bit unchanged %d, and the breath is exactly %.1f dB. At +1 (Pace forward) it moves the hiss %.2f dB RMS with %ld swings of sign in 580 s, at -1 (laid back) %.2f dB RMS with %ld (want 1.5 to 3.0 dB RMS each, and forward at least 2.5 times as busy), at 1.5 the peak is %.2f dB (want 6.0 at most). The hiss level overall moves %.2f dB against no influence (want under 1.0)",
            zero == plain && b0.outputDb == bPlain.outputDb, b0.peak, fwd.rms, fwd.crossings, lay.rms, lay.crossings, big.peak, fwd.outputDb - b0.outputDb);
        report(text, zero == plain && b0.peak == 0.0 && fwd.rms > 1.5 && fwd.rms < 3.0 && lay.rms > 1.5 && lay.rms < 3.0
                     && static_cast<double>(fwd.crossings) > 2.5 * static_cast<double>(lay.crossings)
                     && big.peak <= 6.0 + 1.0e-9 && std::abs(fwd.outputDb - b0.outputDb) < 1.0);
    }

    // 15. ECHO positive from PACE: looseness in the repeat spacing.
    {
        struct Loose { double rmsPercent, peakPitchCents; long crossings; double tailPeak; };

        const auto run = [&](double n, bool plainCall, std::vector<float>* out)
        {
            EchoEngine e;
            e.prepare(fs, 31);
            e.setKnob(0.8);   // the original far end: 700 ms

            if (! plainCall)
                e.setLoosenessInfluence(n);

            e.reset(31);

            Loose r { 0, 0, 0, 0 };
            double sq = 0, last = 0, prev = 0, steepest = 0;
            long count = 0;
            const long total = static_cast<long>(300 * fs), skip = static_cast<long>(10 * fs);

            for (long i = 0; i < total; ++i)
            {
                float l = i == 5000 ? 0.5f : 0.0f, rr = l;
                e.processStereo(l, rr, 0.0);

                if (out && i < 90000)
                    out->push_back(l);

                if (i > static_cast<long>(50 * fs) && i < static_cast<long>(60 * fs))
                    r.tailPeak = std::max(r.tailPeak, static_cast<double>(std::abs(l)));

                const double v = e.loosenessNow();

                if (i >= skip)
                {
                    sq += v * v;
                    steepest = std::max(steepest, std::abs(v - last) * fs);
                    r.crossings += (prev * v < 0.0) ? 1 : 0;
                    ++count;
                }

                last = v;
                prev = v;
            }

            r.rmsPercent = 100.0 * std::sqrt(sq / static_cast<double>(count));
            r.peakPitchCents = centsPerSpeedFraction * steepest * 0.7;   // slope of the spacing times the 0.7 s delay
            return r;
        };

        std::vector<float> zero, plain, on;
        const Loose l0 = run(0.0, false, &zero), lPlain = run(0.0, true, &plain);
        const Loose fwd = run(1.0, false, &on), lay = run(-1.0, false, nullptr), big = run(1.5, false, nullptr), bigLay = run(-1.5, false, nullptr);

        // The first reflection and everything before the second repeat is untouched.
        bool firstSame = true;

        for (size_t i = 0; i < 66000; ++i)
            firstSame = firstSame && on[i] == zero[i];

        std::snprintf(text, sizeof text,
            "15. Repeat looseness, for Pace: at 0 the echo is bit for bit unchanged %d. The first reflection and the sound up to the second repeat are identical with it at +1: %d. Spacing moves %.2f%% RMS at +1 (forward, want 0.12 to 0.4) and %.2f%% RMS at -1 (laid back, want 0.3 to 0.9), forward changes sign %ld times in 290 s and laid back %ld (want forward at least 2.5 times as busy). Repeat pitch bends by at most %.1f cents at +1 and %.1f at -1, %.1f and %.1f at 1.5 (want under 25 at 1). The output 50 to 60 s after the click is %.1e at +1.5 and %.1e at -1.5 (want under 1e-4, so the loop still dies away)",
            zero == plain && l0.rmsPercent == lPlain.rmsPercent, firstSame, fwd.rmsPercent, lay.rmsPercent, fwd.crossings, lay.crossings,
            fwd.peakPitchCents, lay.peakPitchCents, big.peakPitchCents, bigLay.peakPitchCents, big.tailPeak, bigLay.tailPeak);
        report(text, zero == plain && firstSame && l0.rmsPercent == 0.0
                     && fwd.rmsPercent > 0.12 && fwd.rmsPercent < 0.4 && lay.rmsPercent > 0.3 && lay.rmsPercent < 0.9
                     && static_cast<double>(fwd.crossings) > 2.5 * static_cast<double>(lay.crossings)
                     && fwd.peakPitchCents < 25.0 && lay.peakPitchCents < 25.0
                     && big.tailPeak < 1.0e-4 && bigLay.tailPeak < 1.0e-4);
    }

    // 16. PACE negative from ECHO: the movement is heard again, later and fainter.
    {
        struct Run { std::vector<double> cents; double maxOffset, maxStep; };

        const auto wander = [&](double n, bool plainCall)
        {
            WanderMotion m;
            m.prepare(fs, 11);
            m.setKnob(0.0);
            m.setPaceKnob(-0.8);

            if (! plainCall)
                m.setMovementEcho(n);

            m.reset(11);

            Run r { {}, 0, 0 };
            double last = 0;

            for (long i = 0; i < static_cast<long>(600 / m.stepDuration()); ++i)
            {
                m.step();
                const double c = m.lastPitchCents();
                r.cents.push_back(c);
                r.maxOffset = std::max(r.maxOffset, std::abs(m.currentOffset()));

                if (i > 10)
                    r.maxStep = std::max(r.maxStep, std::abs(c - last));

                last = c;
            }

            return r;
        };

        const auto rms = [](const std::vector<double>& v)
        {
            double sq = 0;

            for (size_t i = 3000; i < v.size(); ++i)
                sq += v[i] * v[i];

            return std::sqrt(sq / static_cast<double>(v.size() - 3000));
        };

        const auto correlation = [&](const std::vector<double>& v, double lagSeconds)
        {
            const size_t lag = static_cast<size_t>(lagSeconds / (32.0 / fs));
            double a = 0, b = 0;

            for (size_t i = lag + 3000; i < v.size(); ++i)
            {
                a += v[i] * v[i - lag];
                b += v[i] * v[i];
            }

            return a / b;
        };

        const Run w0 = wander(0.0, false), wPlain = wander(0.0, true);
        const Run near1 = wander(-1.0, false), far1 = wander(1.0, false), near15 = wander(-1.5, false), far15 = wander(1.5, false);

        // Tremor: the same checks on the gain and timing it produces.
        const auto tremor = [&](double n, bool plainCall, std::vector<double>* out)
        {
            TremorMotion m;
            m.prepare(fs, 13);
            m.setKnob(0.0);
            m.setPaceKnob(-0.8);

            if (! plainCall)
                m.setMovementEcho(n);

            m.reset(13);

            double sq = 0, peakDelay = 0;
            long count = 0;

            for (long i = 0; i < static_cast<long>(600 / m.stepDuration()); ++i)
            {
                const auto f = m.step(0.3);

                if (out)
                    out->push_back(f.gainL + f.delayL);

                if (i > 3000)
                {
                    const double d = 20.0 * std::log10(f.gainL);
                    sq += d * d;
                    peakDelay = std::max(peakDelay, std::abs(f.delayL));
                    ++count;
                }
            }

            return std::make_pair(std::sqrt(sq / static_cast<double>(count)), peakDelay);
        };

        std::vector<double> t0v, tPlainV;
        const auto t0 = tremor(0.0, false, &t0v), tPlain = tremor(0.0, true, &tPlainV);
        const auto tNear = tremor(-1.0, false, nullptr), tFar = tremor(1.0, false, nullptr), tBig = tremor(-1.5, false, nullptr);

        const double base = rms(w0.cents);
        const double nearGain = rms(near1.cents) / base, farGain = rms(far1.cents) / base;
        const double lagNear0 = correlation(w0.cents, 0.3), lagNear1 = correlation(near1.cents, 0.3);
        const double lagFar0 = correlation(w0.cents, 1.2), lagFar1 = correlation(far1.cents, 1.2), lagFar15 = correlation(far15.cents, 1.2);

        std::snprintf(text, sizeof text,
            "16. Movement echo, for Pace: at 0 Wander and Tremor are bit for bit unchanged %d. Pitch movement size against none: %.2f with a close copy (-1) and %.2f with a distant one (+1) (want 0.95 to 1.35). Correlation of the pitch with itself 0.3 s earlier goes %.2f to %.2f with the close copy (want up by 0.05), 1.2 s earlier goes %.2f to %.2f with the distant one (want up by 0.1), and stays %.2f at 1.5 (want under 0.6, so no regular pattern). Largest offset %.1f ms at 1.5 (want under 30) and largest step %.2f cents per modulation step against %.2f without (want under 2 times). Tremor level movement %.3f, %.3f and %.3f dB RMS at 0, -1 and +1 (want within 0.8 to 1.4 times of the first), timing peak %.3f ms at -1.5 (want under 0.1)",
            w0.cents == wPlain.cents && t0v == tPlainV && t0.first == tPlain.first, nearGain, farGain, lagNear0, lagNear1, lagFar0, lagFar1, lagFar15,
            std::max(near15.maxOffset, far15.maxOffset) * 1000.0, std::max(near15.maxStep, far15.maxStep), w0.maxStep,
            t0.first, tNear.first, tFar.first, tBig.second * 1000.0);
        report(text, w0.cents == wPlain.cents && t0v == tPlainV
                     && nearGain > 0.95 && nearGain < 1.35 && farGain > 0.95 && farGain < 1.35
                     && lagNear1 > lagNear0 + 0.05 && lagFar1 > lagFar0 + 0.1 && lagFar15 < 0.6
                     && std::max(near15.maxOffset, far15.maxOffset) < 0.030
                     && std::max(near15.maxStep, far15.maxStep) < 2.0 * w0.maxStep + 0.01
                     && tNear.first > 0.8 * t0.first && tNear.first < 1.4 * t0.first && tFar.first > 0.8 * t0.first && tFar.first < 1.4 * t0.first
                     && tBig.second < 0.0001);
    }

    // 17. PACE positive from DUST: fine, quick nudges in the movement.
    {
        const auto wander = [&](double n, bool plainCall, double wanderKnob, double* maxOffset)
        {
            WanderMotion m;
            m.prepare(fs, 11);
            m.setKnob(wanderKnob);
            m.setPaceKnob(0.8);

            if (! plainCall)
                m.setMovementGrain(n);

            m.reset(11);

            std::vector<double> v;
            double mo = 0;

            for (long i = 0; i < static_cast<long>(600 / m.stepDuration()); ++i)
            {
                m.step();
                v.push_back(m.lastPitchCents());
                mo = std::max(mo, std::abs(m.currentOffset()));
            }

            if (maxOffset)
                *maxOffset = mo;

            return v;
        };

        struct Added { double rms, peak, eventsPerSecond; };

        const auto added = [&](const std::vector<double>& on, const std::vector<double>& off)
        {
            Added a { 0, 0, 0 };
            double sq = 0;
            long events = 0;
            bool high = false;

            for (size_t i = 3000; i < on.size(); ++i)
            {
                const double d = on[i] - off[i];
                sq += d * d;
                a.peak = std::max(a.peak, std::abs(d));

                const bool now = std::abs(d) > 0.7;
                events += (now && ! high) ? 1 : 0;
                high = now;
            }

            const double seconds = static_cast<double>(on.size() - 3000) * 32.0 / fs;
            a.rms = std::sqrt(sq / static_cast<double>(on.size() - 3000));
            a.eventsPerSecond = static_cast<double>(events) / seconds;
            return a;
        };

        double offHiss = 0, offCrackle = 0, offBig = 0;
        const auto base = wander(0.0, true, 0.0, nullptr);
        const auto zero = wander(0.0, false, 0.0, nullptr);
        const auto hiss = wander(1.0, false, 0.0, &offHiss), crackle = wander(-1.0, false, 0.0, &offCrackle), big = wander(-1.5, false, 0.0, &offBig);

        const Added aHiss = added(hiss, base), aCrackle = added(crackle, base), aBig = added(big, base);

        // Tremor.
        const auto tremor = [&](double n, bool plainCall, std::vector<double>* out)
        {
            TremorMotion m;
            m.prepare(fs, 13);
            m.setKnob(0.0);
            m.setPaceKnob(0.8);

            if (! plainCall)
                m.setMovementGrain(n);

            m.reset(13);

            double sq = 0, peakDelay = 0;
            long count = 0;

            for (long i = 0; i < static_cast<long>(600 / m.stepDuration()); ++i)
            {
                const auto f = m.step(0.3);

                if (out)
                    out->push_back(f.gainL + f.delayL);

                if (i > 3000)
                {
                    const double d = 20.0 * std::log10(f.gainL);
                    sq += d * d;
                    peakDelay = std::max(peakDelay, std::abs(f.delayL));
                    ++count;
                }
            }

            return std::make_pair(std::sqrt(sq / static_cast<double>(count)), peakDelay);
        };

        std::vector<double> t0v, tPlainV;
        const auto t0 = tremor(0.0, false, &t0v), tPlain = tremor(0.0, true, &tPlainV);
        const auto tHiss = tremor(1.0, false, nullptr), tCrackle = tremor(-1.0, false, nullptr), tBig = tremor(-1.5, false, nullptr);

        std::snprintf(text, sizeof text,
            "17. Movement grain, for Pace: at 0 Wander and Tremor are bit for bit unchanged %d, and the grain draws from its own random stream, so the rest of the movement is the same with it on (measured as the added movement below). Pitch movement added: %.2f cents RMS with hiss (+1, want 0.5 to 1.8) and %.2f with crackle (-1, want 0.5 to 2.2). Crackle makes %.2f nudges over 0.7 cents per second (want 0.7 to 3.0), hiss %.1f (want 3 to 15, a quick fidget). Largest nudge %.1f cents at -1 and %.1f at -1.5 (want under 12). Largest offset %.1f ms (want under 30). Tremor level movement %.3f, %.3f and %.3f dB RMS at 0, +1 and -1 (want within 0.8 to 1.4 times of the first), timing peak %.3f ms at -1.5 (want under 0.1)",
            w0Same(base, zero) && t0v == tPlainV && t0.first == tPlain.first, aHiss.rms, aCrackle.rms, aCrackle.eventsPerSecond, aHiss.eventsPerSecond,
            aCrackle.peak, aBig.peak, std::max({ offHiss, offCrackle, offBig }) * 1000.0, t0.first, tHiss.first, tCrackle.first, tBig.second * 1000.0);
        report(text, w0Same(base, zero) && t0v == tPlainV
                     && aHiss.rms > 0.5 && aHiss.rms < 1.8 && aCrackle.rms > 0.5 && aCrackle.rms < 2.2
                     && aCrackle.eventsPerSecond > 0.7 && aCrackle.eventsPerSecond < 3.0 && aHiss.eventsPerSecond > 3.0 && aHiss.eventsPerSecond < 15.0
                     && aCrackle.peak < 12.0 && aBig.peak < 12.0
                     && std::max({ offHiss, offCrackle, offBig }) < 0.030
                     && tHiss.first > 0.8 * t0.first && tHiss.first < 1.4 * t0.first && tCrackle.first > 0.8 * t0.first && tCrackle.first < 1.4 * t0.first
                     && tBig.second < 0.0001);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
