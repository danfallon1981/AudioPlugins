#include "../../Source/Tremor.h"
#include <algorithm>
#include <complex>
#include <cstdio>
#include <vector>

using namespace driftloom;

static int fails = 0;
static const double pi = 3.14159265358979323846;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

//==============================================================================
// IQ demodulation of one channel at a known tone. Gives magnitude and phase
// every millisecond.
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

struct Stats
{
    double rms = 0, p999 = 0, maxAbs = 0, mean = 0;
};

static Stats statsOf(const std::vector<double>& x)
{
    Stats s;
    double sum = 0, sq = 0;

    for (double v : x)
        sum += v;

    s.mean = sum / static_cast<double>(x.size());

    std::vector<double> dev;
    dev.reserve(x.size());

    for (double v : x)
    {
        const double d = v - s.mean;
        sq += d * d;
        dev.push_back(std::abs(d));
        s.maxAbs = std::max(s.maxAbs, std::abs(d));
    }

    s.rms = std::sqrt(sq / static_cast<double>(x.size()));

    const size_t index = static_cast<size_t>(0.999 * static_cast<double>(dev.size() - 1));
    std::nth_element(dev.begin(), dev.begin() + static_cast<long>(index), dev.end());
    s.p999 = dev[index];

    return s;
}

//==============================================================================
struct Tracks
{
    std::vector<double> levelDb;      // left channel level, dB
    std::vector<double> balanceDb;    // left minus right level, dB
    std::vector<double> timeSeconds;  // left minus right time, seconds
    std::vector<double> centsL, centsR;
};

// Runs a tone through the engine and measures it once a millisecond.
static Tracks run(double fs, double knob, double toneHz, double seconds, double warmup,
                  std::uint64_t seed, double amplitude = 0.5)
{
    TremorEngine e;
    e.prepare(fs, seed);
    e.setKnob(knob);

    Demod dl(fs, toneHz), dr(fs, toneHz);
    const int decimation = static_cast<int>(std::lround(fs / 1000.0));
    const double w0 = 2.0 * pi * toneHz / fs;
    const double decDt = static_cast<double>(decimation) / fs;

    std::complex<double> prevL(1, 0), prevR(1, 0);
    Tracks t;

    const long total = static_cast<long>((seconds + warmup) * fs);
    const long skip = static_cast<long>(warmup * fs);

    for (long n = 0; n < total; ++n)
    {
        float l = static_cast<float>(amplitude * std::sin(w0 * static_cast<double>(n)));
        float r = l;
        e.processStereo(l, r);

        dl.push(l, n);
        dr.push(r, n);

        if (n % decimation == 0)
        {
            if (n > skip)
            {
                t.levelDb.push_back(20.0 * std::log10(2.0 * std::abs(dl.out) / amplitude));
                t.balanceDb.push_back(20.0 * std::log10(std::abs(dl.out) / std::abs(dr.out)));
                t.timeSeconds.push_back(std::arg(dl.out * std::conj(dr.out)) / w0 / fs);

                const double fl = toneHz + std::arg(dl.out * std::conj(prevL)) / (2.0 * pi * decDt);
                const double fr = toneHz + std::arg(dr.out * std::conj(prevR)) / (2.0 * pi * decDt);
                t.centsL.push_back(1200.0 * std::log2(fl / toneHz));
                t.centsR.push_back(1200.0 * std::log2(fr / toneHz));
            }

            prevL = dl.out;
            prevR = dr.out;
        }
    }

    return t;
}

//==============================================================================
int main()
{
    char text[500];
    const double fs = 48000.0;

    // 1. Mapping: anchors exact, smooth with the knob.
    {
        const auto n = tremorMapping(-0.8), c = tremorMapping(0.0), p = tremorMapping(0.8);   // 80% of turn is the original far end
        const auto near = [](double x, double y) { return std::abs(x - y) <= 1e-9 * std::max(1e-6, std::abs(y)); };
        const bool anchors = near(n.sagDb, 1.9) && near(c.sagDb, 0.0) && near(p.sagDb, 0.0)
                          && near(n.ampDb, 0.135) && near(c.ampDb, 0.0473) && near(p.ampDb, 0.54)
                          && near(p.levelDb, 0.675) && near(p.stereoTime, 67.0e-6) && near(n.stereoTime, 170.0e-6);

        double worst = 0;

        for (double k = -1.0; k < 1.0; k += 0.001)
        {
            const auto a = tremorMapping(k), b = tremorMapping(k + 0.001);
            worst = std::max({ worst, std::abs(b.ampDb / a.ampDb - 1.0), std::abs(b.ampHz / a.ampHz - 1.0),
                               std::abs(b.levelDb / a.levelDb - 1.0), std::abs(b.stereoTime / a.stereoTime - 1.0),
                               std::abs(b.commonTime / a.commonTime - 1.0), std::abs(b.commonHz / a.commonHz - 1.0) });
        }

        std::snprintf(text, sizeof text,
            "1. Mapping anchors exact %d, largest change per 0.001 of knob %.2f%% (want under 1%%)", anchors, worst * 100.0);
        report(text, anchors && worst < 0.01);
    }

    // 2 to 4. Level, balance, timing and pitch of a tone, 600 s per setting after 60 s of warm-up.
    struct Case { double knob; const char* name; };
    const Case cases[] = { { -0.8, "knob -80%" }, { 0.0, "knob 0%" }, { 0.8, "knob +80%" } };

    std::vector<Tracks> level, stereo;

    for (const auto& c : cases)
    {
        level.push_back(run(fs, c.knob, 1000.0, 600.0, 60.0, 31));
        stereo.push_back(run(fs, c.knob, 500.0, 600.0, 60.0, 32));
    }

    {
        // Level movement (without the static sag), left minus right balance.
        const double ampLo[3] = { 0.08, 0.03, 0.40 }, ampHi[3] = { 0.22, 0.08, 0.68 };
        const double balLo[3] = { 0.14, 0.03, 0.50 }, balHi[3] = { 0.27, 0.07, 0.86 };
        const double p999Max[3] = { 0.8, 0.27, 2.0 };

        for (size_t i = 0; i < 3; ++i)
        {
            const Stats a = statsOf(level[i].levelDb), b = statsOf(level[i].balanceDb);
            std::snprintf(text, sizeof text,
                "2. Level at %-10s: movement RMS %.3f dB (want %.2f to %.2f), 99.9%% %.2f dB (want under %.2f); L/R balance RMS %.3f dB (want %.2f to %.2f)",
                cases[i].name, a.rms, ampLo[i], ampHi[i], a.p999, p999Max[i], b.rms, balLo[i], balHi[i]);
            report(text, a.rms >= ampLo[i] && a.rms <= ampHi[i] && a.p999 <= p999Max[i]
                         && b.rms >= balLo[i] && b.rms <= balHi[i]);
        }
    }

    {
        const double lo[3] = { 110e-6, 4e-6, 45e-6 }, hi[3] = { 230e-6, 11e-6, 90e-6 };
        double allMax = 0;

        for (size_t i = 0; i < 3; ++i)
        {
            const Stats s = statsOf(stereo[i].timeSeconds);
            allMax = std::max(allMax, s.maxAbs);
            std::snprintf(text, sizeof text,
                "3. L/R timing at %-10s: RMS %.1f microseconds (want %.0f to %.0f), 99.9%% %.0f, max %.0f (cap 500)",
                cases[i].name, s.rms * 1e6, lo[i] * 1e6, hi[i] * 1e6, s.p999 * 1e6, s.maxAbs * 1e6);
            report(text, s.rms >= lo[i] && s.rms <= hi[i] && s.maxAbs < 500e-6);
        }
    }

    {
        double worst = 0;

        for (size_t i = 0; i < 3; ++i)
        {
            worst = std::max({ worst, statsOf(level[i].centsL).maxAbs, statsOf(level[i].centsR).maxAbs,
                               statsOf(stereo[i].centsL).maxAbs, statsOf(stereo[i].centsR).maxAbs });
        }

        // Knob jumping between extremes every 3 s.
        {
            TremorEngine e;
            e.prepare(fs, 77);

            Demod d(fs, 1000.0);
            const int decimation = 48;
            const double w0 = 2.0 * pi * 1000.0 / fs;
            std::complex<double> prev(1, 0);
            Rng jump(5);
            double worstJump = 0;

            for (long n = 0; n < static_cast<long>(300 * fs); ++n)
            {
                if (n % static_cast<long>(3 * fs) == 0)
                    e.setKnob(jump.uniform() * 2.0 - 1.0);

                float l = 0.5f * static_cast<float>(std::sin(w0 * static_cast<double>(n))), r = l;
                e.processStereo(l, r);
                d.push(l, n);

                if (n % decimation == 0)
                {
                    if (n > static_cast<long>(5 * fs))
                    {
                        const double f = 1000.0 + std::arg(d.out * std::conj(prev)) / (2.0 * pi * 0.001);
                        worstJump = std::max(worstJump, std::abs(1200.0 * std::log2(f / 1000.0)));
                    }

                    prev = d.out;
                }
            }

            worst = std::max(worst, worstJump);
        }

        std::snprintf(text, sizeof text,
            "4. Largest pitch change of a tone through Tremor, three settings and a knob that jumps every 3 s: %.3f cents (want under 1.15: the slope limit is 0.87 and the measurement adds noise when the level moves more. Test 8 checks the limit itself)", worst);
        report(text, worst < 1.15);
    }

    // 3c. Headroom: the last fifth of the knob goes a little further.
    {
        for (double knob : { -1.0, 1.0 })
        {
            const auto lv = run(fs, knob, 1000.0, 600.0, 60.0, 31);
            const auto st = run(fs, knob, 500.0, 600.0, 60.0, 32);
            const auto& a80 = level[knob < 0 ? 0 : 2];
            const auto& s80 = stereo[knob < 0 ? 0 : 2];

            const double level1 = statsOf(lv.levelDb).rms, level0 = statsOf(a80.levelDb).rms;
            const double bal1 = statsOf(lv.balanceDb).rms, bal0 = statsOf(a80.balanceDb).rms;
            const double time1 = statsOf(st.timeSeconds).rms, time0 = statsOf(s80.timeSeconds).rms;
            const double pitch = std::max({ statsOf(lv.centsL).maxAbs, statsOf(lv.centsR).maxAbs, statsOf(st.centsL).maxAbs, statsOf(st.centsR).maxAbs });

            std::snprintf(text, sizeof text,
                "3c. Headroom at knob %+.0f%%: level RMS %.3f dB against %.3f at 80%% (want 1.05 to 1.45 times), balance %.3f against %.3f, timing %.0f against %.0f microseconds (largest %.0f, cap 500), worst pitch change %.2f cents (want under 1.15)",
                knob * 100.0, level1, level0, bal1, bal0, time1 * 1e6, time0 * 1e6, statsOf(st.timeSeconds).maxAbs * 1e6, pitch);
            report(text, level1 > 1.05 * level0 && level1 < 1.45 * level0 && bal1 > 1.05 * bal0 && bal1 < 1.45 * bal0
                         && statsOf(st.timeSeconds).maxAbs < 500e-6 && pitch < 1.15);
        }
    }

    // 5. Sag: a quiet probe tone, with a loud tone in the middle.
    {
        TremorEngine e;
        e.prepare(fs, 9);
        e.setKnob(-0.8);
        e.setMotionScale(0.0);   // only the sag, no random movement

        Demod d(fs, 1000.0);
        const double w0 = 2.0 * pi * 1000.0 / fs;
        const double w1 = 2.0 * pi * 300.0 / fs;
        const int loudStart = 20, loudEnd = 40, total = 70;
        std::vector<double> gainDb;

        for (long n = 0; n < static_cast<long>(total * fs); ++n)
        {
            const double t = static_cast<double>(n) / fs;
            double x = 0.01 * std::sin(w0 * static_cast<double>(n));

            if (t >= loudStart && t < loudEnd)
                x += 0.5 * std::sin(w1 * static_cast<double>(n));

            float l = static_cast<float>(x), r = l;
            e.processStereo(l, r);
            d.push(l, n);

            if (n % 48 == 0)
                gainDb.push_back(20.0 * std::log10(2.0 * std::abs(d.out) / 0.01));
        }

        const double quiet = gainDb[static_cast<size_t>(10 * 1000)];
        double deepest = 0;

        // The demodulator rings for a few milliseconds when the loud tone starts and
        // stops, so the steady part and the recovery are read after that.
        // The probe reads a little high and low around the true gain, so the sag is the
        // mean over the steady part, not the single lowest reading.
        double sagSum = 0;
        size_t sagCount = 0;

        for (size_t i = static_cast<size_t>((loudStart + 2) * 1000); i < static_cast<size_t>(loudEnd * 1000 - 100); ++i)
        {
            sagSum += gainDb[i] - quiet;
            ++sagCount;
        }

        deepest = sagSum / static_cast<double>(sagCount);

        // Time after the loud part ends for the sag to halve, and to fall to 10%.
        double half = -1, tenth = -1;

        for (size_t i = static_cast<size_t>(loudEnd * 1000 + 50); i < gainDb.size(); ++i)
        {
            const double sag = gainDb[i] - quiet;
            const double elapsed = (static_cast<double>(i) - loudEnd * 1000.0) / 1000.0;

            if (half < 0 && sag > deepest * 0.5)
                half = elapsed;

            if (tenth < 0 && sag > deepest * 0.1)
                tenth = elapsed;
        }

        std::snprintf(text, sizeof text,
            "5. Sag at 7 o'clock after a loud tone: steady sag %.2f dB (want -1.3 to -1.9, the limit is -1.9), halves in %.2f s (want 0.5 to 2), falls to 10%% in %.2f s",
            deepest, half, tenth);
        report(text, deepest < -1.3 && deepest > -1.9 && half > 0.5 && half < 2.0);
    }

    // 6. Silence in gives exactly silence out, at every setting.
    {
        bool silent = true;

        for (double knob : { -1.0, -0.5, 0.0, 0.5, 1.0 })
        {
            TremorEngine e;
            e.prepare(fs, 3);
            e.setKnob(knob);

            for (long n = 0; n < static_cast<long>(20 * fs); ++n)
            {
                float l = 0.0f, r = 0.0f;
                e.processStereo(l, r);
                silent = silent && l == 0.0f && r == 0.0f;
            }
        }

        report("6. Silence in gives exactly silence out at five knob positions", silent);
    }

    // 7. Latency: with the random movement frozen, an impulse comes out exactly baseDelay samples later.
    {
        bool ok = true;
        double worst = 0;

        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            TremorEngine e;
            e.prepare(rate, 1);
            e.setKnob(0.0);
            e.setMotionScale(0.0);

            const int latency = e.latencySamples();
            double num = 0, den = 0, peak = 0;

            for (int n = 0; n < latency + 400; ++n)
            {
                float l = n == 100 ? 1.0f : 0.0f, r = l;
                e.processStereo(l, r);
                num += l * n;
                den += l;
                peak = std::max(peak, static_cast<double>(std::abs(l)));
            }

            const double position = num / den - 100;
            worst = std::max(worst, std::abs(position - latency));
            ok = ok && std::abs(position - latency) < 0.01 && latency == static_cast<int>(std::lround(0.0006 * rate))
                    && std::abs(peak - 1.0) < 1e-6;
        }

        std::snprintf(text, sizeof text,
            "7. Frozen, an impulse is delayed by exactly the reported latency at 44.1, 48 and 96 kHz: worst error %.4f samples (want under 0.01), gain 1", worst);
        report(text, ok);
    }

    // 8. Delay stays inside its cap and its slope inside the limit, over simulated hours.
    {
        bool ok = true;
        double largest = 0, steepest = 0;

        for (int mode = 0; mode < 4; ++mode)
        {
            TremorMotion m;
            m.prepare(fs, 500 + static_cast<std::uint64_t>(mode));

            const double knobs[3] = { -1.0, 0.0, 1.0 };

            if (mode < 3)
                m.setKnob(knobs[mode]);

            Rng jump(8);
            double lastL = 0, lastR = 0;
            const long steps = static_cast<long>(3600.0 / m.stepDuration());

            for (long i = 0; i < steps; ++i)
            {
                if (mode == 3 && i % static_cast<long>(5.0 / m.stepDuration()) == 0)
                    m.setKnob(jump.uniform() * 2.0 - 1.0);

                const TremorFrame f = m.step(i % 200000 < 100000 ? 0.4 : 0.0);

                largest = std::max({ largest, std::abs(f.delayL), std::abs(f.delayR) });
                steepest = std::max({ steepest, std::abs(f.delayL - lastL) / m.stepDuration(),
                                      std::abs(f.delayR - lastR) / m.stepDuration() });
                lastL = f.delayL;
                lastR = f.delayR;
            }
        }

        const double baseSamples = std::lround(tremorBaseDelaySeconds * 44100.0);
        const double minDelaySamples = baseSamples - largest * 44100.0;
        ok = largest <= 450e-6 && steepest <= tremorMaxSlope * (1.0 + 1e-9) && minDelaySamples >= 2.0;

        std::snprintf(text, sizeof text,
            "8. Four simulated hours: largest delay change %.0f microseconds (cap 450), steepest slope %.4f%% (limit 0.0500%%), shortest delay %.1f samples at 44.1 kHz (want at least 2)",
            largest * 1e6, steepest * 100.0, minDelaySamples);
        report(text, ok);
    }

    // 9. Repeatability: same seed gives identical output, a different seed does not.
    {
        const auto render = [&](std::uint64_t seed)
        {
            TremorEngine e;
            e.prepare(fs, seed);
            e.setKnob(0.7);
            std::vector<float> out;

            for (int n = 0; n < 96000; ++n)
            {
                float l = 0.5f * static_cast<float>(std::sin(0.13 * n)), r = l;
                e.processStereo(l, r);
                out.push_back(l);
                out.push_back(r);
            }

            return out;
        };

        const auto a = render(1), b = render(1), c = render(2);
        report("9. Same seed repeats exactly, a different seed gives different output", a == b && a != c);
    }

    // 10. No clicks while the knob sweeps from 7 to 5 o'clock. A sine obeys
    //     x'' = -w^2 x, so any step in level or timing shows up as a residual.
    //     The random level movement itself changes slope every 32 samples, which
    //     gives a few percent. A step of 0.1 dB in one sample would give about 70%.
    {
        TremorEngine e;
        e.prepare(fs, 6);

        const double w = 2.0 * pi * 1000.0 / fs;
        std::vector<double> y;
        y.reserve(static_cast<size_t>(30 * fs));

        for (long n = 0; n < static_cast<long>(30 * fs); ++n)
        {
            e.setKnob(-1.0 + 2.0 * static_cast<double>(n) / (30.0 * fs));

            float l = 0.5f * static_cast<float>(std::sin(w * static_cast<double>(n))), r = l;
            e.processStereo(l, r);
            y.push_back(l);
        }

        double worst = 0;

        for (size_t n = 3000; n + 1 < y.size(); ++n)
            worst = std::max(worst, std::abs(y[n + 1] - 2.0 * y[n] + y[n - 1] + w * w * y[n]));

        const double ratio = worst / (0.5 * w * w);
        std::snprintf(text, sizeof text,
            "10. Largest residual of x'' + w^2 x during a 30 s sweep, against the size of the sine's own curvature: %.2f%% (want under 10%%)", ratio * 100.0);
        report(text, ratio < 0.10);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
