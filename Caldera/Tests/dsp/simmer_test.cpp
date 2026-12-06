#include "../../Source/Heat.h"
#include "../../Source/Makeup.h"
#include "../../Source/OrganicMod.h"
#include "../../Source/Pressure.h"

#include <chrono>
#include <cstdio>
#include <vector>

using namespace caldera;

static int fails = 0;
static const double kPi = 3.14159265358979323846;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

static double toDb(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-15)); }

// Pressure then Heat then makeup, dual mono, as the plugin runs them.
struct Chain
{
    PressureEngine pressure;
    HeatEngine heat;
    double makeup = std::pow(10.0, simmerMakeupDb / 20.0);

    explicit Chain(double fs, bool useMakeup = true)
    {
        pressure.prepare(fs);
        heat.prepare(fs);

        if (! useMakeup)
            makeup = 1.0;
    }

    double process(double x) noexcept
    {
        float l = static_cast<float>(x), r = static_cast<float>(x);
        pressure.processStereo(l, r);
        return heat.process(0, static_cast<double>(l)) * makeup;
    }
};

// Amplitude of one frequency in x[from, to), by correlation. Use whole cycles.
static double amplitudeAt(const std::vector<double>& x, double fs, double hz, size_t from, size_t to)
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

static std::vector<double> sineThrough(Chain& c, double fs, double hz, double amp, size_t n)
{
    std::vector<double> y(n);

    for (size_t i = 0; i < n; ++i)
        y[i] = c.process(amp * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs));

    return y;
}

// Pink noise (Paul Kellet's filter), scaled to a given RMS.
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

int main()
{
    char text[600];
    const double fs = 48000.0;
    const size_t second = 48000;

    // 1. The 4x oversampler on its own: flat gain in the audible range, no gain at DC.
    {
        double worst = 0, atDc = 0;
        double g[4] = {};
        const double tones[4] = { 100.0, 1000.0, 10000.0, 18000.0 };

        for (int t = 0; t < 4; ++t)
        {
            Oversampler4 os;
            std::vector<double> y(second);

            for (size_t i = 0; i < second; ++i)
            {
                std::array<double, 4> v;
                os.up(0.5 * std::sin(2.0 * kPi * tones[t] * static_cast<double>(i) / fs), v);
                y[i] = os.down(v);
            }

            g[t] = toDb(amplitudeAt(y, fs, tones[t], 24000, 48000) / 0.5);
            worst = std::max(worst, std::abs(g[t]));
        }

        {
            Oversampler4 os;
            for (size_t i = 0; i < 4000; ++i)
            {
                std::array<double, 4> v;
                os.up(0.5, v);
                atDc = os.down(v);
            }
        }

        std::snprintf(text, sizeof text,
            "1. Oversampler up then down: gain at 100 Hz, 1, 10 and 18 kHz is %.3f, %.3f, %.3f and %.3f dB, DC %.4f (want within 0.3 dB, DC 0.5)",
            g[0], g[1], g[2], g[3], atDc);
        report(text, worst < 0.3 && std::abs(atDc - 0.5) < 1e-3);
    }

    // 2. Heat alone: harmonics of a 1 kHz sine at -18 dBFS.
    double heatSecond = 0, heatThird = 0;
    {
        HeatEngine h;
        h.prepare(fs);
        const double A = std::pow(10.0, -18.0 / 20.0);
        std::vector<double> y(2 * second);

        for (size_t i = 0; i < y.size(); ++i)
            y[i] = h.process(0, A * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(i) / fs));

        const double f1 = amplitudeAt(y, fs, 1000.0, second, 2 * second);
        heatSecond = 100.0 * amplitudeAt(y, fs, 2000.0, second, 2 * second) / f1;
        heatThird = 100.0 * amplitudeAt(y, fs, 3000.0, second, 2 * second) / f1;

        std::snprintf(text, sizeof text,
            "2. Heat alone, 1 kHz at -18 dBFS: second harmonic %.2f%%, third %.2f%%, gain %.2f dB (small signals want unity)",
            heatSecond, heatThird, toDb(f1 / A));
        report(text, true);
    }

    // 3. The whole Simmer chain, without makeup: harmonics at -18 dBFS and the targets (2.0% and 1.2%).
    {
        Chain c(fs, false);
        const double A = std::pow(10.0, -18.0 / 20.0);
        const auto y = sineThrough(c, fs, 1000.0, A, 2 * second);
        const double f1 = amplitudeAt(y, fs, 1000.0, second, 2 * second);
        const double h2 = 100.0 * amplitudeAt(y, fs, 2000.0, second, 2 * second) / f1;
        const double h3 = 100.0 * amplitudeAt(y, fs, 3000.0, second, 2 * second) / f1;

        std::snprintf(text, sizeof text,
            "3. Pressure and Heat, 1 kHz at -18 dBFS: second harmonic %.2f%%, third %.2f%% (want 2.0%% and 1.2%% within 0.15)", h2, h3);
        report(text, std::abs(h2 - 2.0) < 0.15 && std::abs(h3 - 1.2) < 0.15);
    }

    // 4. Level change of a 1 kHz sine at several levels, without makeup. A -6 dBFS peak should take about 4 dB.
    {
        const double levels[6] = { -60.0, -40.0, -30.0, -18.0, -12.0, -6.0 };
        double change[6];

        for (int i = 0; i < 6; ++i)
        {
            Chain c(fs, false);
            const double A = std::pow(10.0, levels[i] / 20.0);
            const auto y = sineThrough(c, fs, 1000.0, A, 2 * second);
            change[i] = toDb(amplitudeAt(y, fs, 1000.0, second, 2 * second) / A);
        }

        std::snprintf(text, sizeof text,
            "4. Fundamental level change at -60, -40, -30, -18, -12 and -6 dBFS: %.2f, %.2f, %.2f, %.2f, %.2f and %.2f dB (want about 0 at the bottom; the compressor takes 1.4 dB at -6 dBFS and the shaper about 3 more)",
            change[0], change[1], change[2], change[3], change[4], change[5]);
        report(text, std::abs(change[0]) < 0.05 && std::abs(change[1]) < 0.1 && change[5] < -3.5 && change[5] > -5.5);
    }

    // 5. Aliasing. A 9 kHz sine at -6 dBFS: the third harmonic (27 kHz) folds to 21 kHz, which sits in the half-band's
    //    transition band, so it is only partly removed. An 11 kHz sine: the third harmonic (33 kHz) folds to 15 kHz,
    //    well inside the stop band. The fifth of 9 kHz (45 kHz) folds to 3 kHz.
    {
        double res[2][3];

        for (int o = 0; o < 2; ++o)
        {
            for (int tone = 0; tone < 2; ++tone)
            {
                HeatEngine h;
                h.prepare(fs);
                h.setOversampling(o == 1);
                const double hz = tone == 0 ? 9000.0 : 11000.0;
                const double A = std::pow(10.0, -6.0 / 20.0);
                std::vector<double> y(2 * second);

                for (size_t i = 0; i < y.size(); ++i)
                    y[i] = h.process(0, A * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs));

                const double f1 = amplitudeAt(y, fs, hz, second, 2 * second);

                if (tone == 0)
                {
                    res[o][0] = toDb(amplitudeAt(y, fs, 21000.0, second, 2 * second) / f1);
                    res[o][1] = toDb(amplitudeAt(y, fs, 3000.0, second, 2 * second) / f1);
                }
                else
                {
                    res[o][2] = toDb(amplitudeAt(y, fs, 15000.0, second, 2 * second) / f1);
                }
            }
        }

        std::snprintf(text, sizeof text,
            "5. Aliasing at -6 dBFS. 9 kHz: folded third %.1f dB with 4x and %.1f dB without, folded fifth %.1f and %.1f dB. 11 kHz: folded third %.1f dB with 4x and %.1f dB without (want 4x below -50 on 9 kHz, below -75 on 11 kHz and the fifth, and at least 30 dB better each time)",
            res[1][0], res[0][0], res[1][1], res[0][1], res[1][2], res[0][2]);
        report(text, res[1][0] < -50.0 && res[1][0] < res[0][0] - 30.0
                  && res[1][1] < -75.0 && res[1][1] < res[0][1] - 30.0
                  && res[1][2] < -75.0 && res[1][2] < res[0][2] - 30.0);
    }

    // 6. The compressor's static curve against the formula, and its attack and release times.
    {
        const PressureSettings s = pressureSimmer();
        double worst = 0;

        for (double level : { -40.0, -30.0, -24.0, -21.0, -18.0, -15.0, -12.0, -6.0, 0.0 })
        {
            PressureEngine p;
            p.prepare(fs);
            const double A = std::pow(10.0, level / 20.0);
            float l = 0, r = 0;

            // A constant level is the cleanest way to read the curve.
            for (size_t i = 0; i < 2 * second; ++i)
            {
                l = r = static_cast<float>(A);
                p.processStereo(l, r);
            }

            worst = std::max(worst, std::abs(p.gainReductionDb() - pressureGainReductionDb(s, level)));
        }

        // Attack: from silence to -6 dBFS. Time to reach 63% of the final reduction.
        PressureEngine p;
        p.prepare(fs);
        const double final = pressureGainReductionDb(s, -6.0);
        double attackMs = -1;
        float l, r;

        for (size_t i = 0; i < second; ++i)
        {
            l = r = static_cast<float>(std::pow(10.0, -6.0 / 20.0));
            p.processStereo(l, r);

            if (attackMs < 0 && p.gainReductionDb() <= 0.632 * final)
                attackMs = 1000.0 * static_cast<double>(i + 1) / fs;
        }

        // Release: from that state to silence. Time to fall to 37% of the reduction.
        const double held = p.gainReductionDb();
        double releaseMs = -1;

        for (size_t i = 0; i < second; ++i)
        {
            l = r = 0.0f;
            p.processStereo(l, r);

            if (releaseMs < 0 && p.gainReductionDb() >= 0.368 * held)
                releaseMs = 1000.0 * static_cast<double>(i + 1) / fs;
        }

        std::snprintf(text, sizeof text,
            "6. Compressor: steady curve within %.4f dB of the formula (want 0.01). Reduction at -6 dBFS is %.2f dB. Attack to 63%% takes %.1f ms (want 10), release to 37%% takes %.1f ms (want 120 plus the 20 ms detector)",
            worst, -final, attackMs, releaseMs);
        report(text, worst < 0.01 && std::abs(attackMs - 10.0) < 1.0 && releaseMs > 115.0 && releaseMs < 150.0);
    }

    // 7. The compressor is linked: a loud and a quiet channel take the same gain.
    {
        PressureEngine p;
        p.prepare(fs);
        double worst = 0;

        for (size_t i = 0; i < 2 * second; ++i)
        {
            const double w = 2.0 * kPi * 440.0 * static_cast<double>(i) / fs;
            const float inL = static_cast<float>(0.5 * std::sin(w)), inR = static_cast<float>(0.02 * std::sin(w));
            float l = inL, r = inR;
            p.processStereo(l, r);

            if (i > second && std::abs(inL) > 0.2f && std::abs(inR) > 0.008f)
                worst = std::max(worst, std::abs(static_cast<double>(l) / inL - static_cast<double>(r) / inR));
        }

        std::snprintf(text, sizeof text, "7. Left and right gain differ by at most %.2e (want 0)", worst);
        report(text, worst < 1e-6);
    }

    // 8. No bass distortion from the compressor: third harmonic of a 100 Hz sine at -12 dBFS, compressor alone.
    {
        PressureEngine p;
        p.prepare(fs);
        const double A = std::pow(10.0, -12.0 / 20.0);
        std::vector<double> y(3 * second);

        for (size_t i = 0; i < y.size(); ++i)
        {
            float l = static_cast<float>(A * std::sin(2.0 * kPi * 100.0 * static_cast<double>(i) / fs)), r = l;
            p.processStereo(l, r);
            y[i] = l;
        }

        const double f1 = amplitudeAt(y, fs, 100.0, 2 * second, 3 * second);
        const double h3 = toDb(amplitudeAt(y, fs, 300.0, 2 * second, 3 * second) / f1);
        const double h2 = toDb(amplitudeAt(y, fs, 200.0, 2 * second, 3 * second) / f1);

        std::snprintf(text, sizeof text,
            "8. Compressor alone on 100 Hz at -12 dBFS: second harmonic %.1f dB, third %.1f dB (want both under -50, so it adds no bass distortion of its own)", h2, h3);
        report(text, h3 < -50.0 && h2 < -50.0);
    }

    // 9. DC: a loud sine through Simmer leaves no offset.
    {
        Chain c(fs, false);
        const auto y = sineThrough(c, fs, 220.0, 0.5, 4 * second);
        double mean = 0;

        for (size_t i = 3 * second; i < 4 * second; ++i)
            mean += y[i];

        mean /= static_cast<double>(second);
        std::snprintf(text, sizeof text, "9. Mean output of a 220 Hz sine at 0.5: %.2e (want under 2e-4)", mean);
        report(text, std::abs(mean) < 2e-4);
    }

    // 10. Silence in gives exactly silence out, and a tail dies away.
    {
        Chain c(fs);
        double peak = 0;

        for (size_t i = 0; i < second; ++i)
            peak = std::max(peak, std::abs(c.process(0.0)));

        const auto burst = sineThrough(c, fs, 300.0, 0.7, second / 2);
        (void) burst;
        double tail = 0;

        for (size_t i = 0; i < 2 * second; ++i)
        {
            const double v = std::abs(c.process(0.0));

            if (i > second)
                tail = std::max(tail, v);
        }

        std::snprintf(text, sizeof text,
            "10. Silence in gives peak %.1e (want exactly 0). One second after a loud burst the tail is %.1f dBFS (want under -100)", peak, toDb(tail));
        report(text, peak == 0.0 && toDb(tail) < -100.0);
    }

    // 11. Stability: 60 s of full-scale noise, no NaN, bounded output.
    {
        Chain c(fs);
        Rng rng;
        rng.reseed(99);
        double peak = 0;
        bool finite = true;

        for (size_t i = 0; i < 60 * second; ++i)
        {
            const double v = c.process(std::max(-1.0, std::min(1.0, rng.gaussian() * 0.6)));
            finite = finite && std::isfinite(v);
            peak = std::max(peak, std::abs(v));
        }

        std::snprintf(text, sizeof text, "11. 60 s of full-scale noise: peak %.3f, all finite %d (want finite and under 1.3: the full-scale noise peaks the oversampler overshoots; the plugin's output soft clip holds 1.0)", peak, finite);
        report(text, finite && peak < 1.3);
    }

    // 12. Level on pink noise at -18 dBFS RMS and on sines, with the makeup gain set in Makeup.h.
    {
        const auto in = pinkNoise(20 * second, std::pow(10.0, -18.0 / 20.0), 5);
        Chain bare(fs, false), made(fs);
        std::vector<double> yBare(in.size()), yMade(in.size());

        for (size_t i = 0; i < in.size(); ++i)
        {
            yBare[i] = bare.process(in[i]);
            yMade[i] = made.process(in[i]);
        }

        const size_t from = 2 * second;
        const double inRms = rmsOf(in, from, in.size());
        const double neededDb = toDb(inRms / rmsOf(yBare, from, in.size()));
        const double pinkDb = toDb(rmsOf(yMade, from, in.size()) / inRms);

        // Where the loss comes from: the compressor's average reduction, and Heat on its own.
        double meanReduction = 0, worstReduction = 0;
        double heatLossDb;
        {
            PressureEngine p;
            p.prepare(fs);
            HeatEngine h;
            h.prepare(fs);
            std::vector<double> afterPressure(in.size()), afterHeat(in.size());

            for (size_t i = 0; i < in.size(); ++i)
            {
                float l = static_cast<float>(in[i]), r = l;
                p.processStereo(l, r);
                afterPressure[i] = l;
                afterHeat[i] = h.process(0, afterPressure[i]);

                if (i >= from)
                {
                    meanReduction += p.gainReductionDb();
                    worstReduction = std::min(worstReduction, p.gainReductionDb());
                }
            }

            meanReduction /= static_cast<double>(in.size() - from);
            heatLossDb = toDb(rmsOf(afterHeat, from, in.size()) / rmsOf(afterPressure, from, in.size()));
        }

        double sineDb[3];
        const double lv[3] = { -30.0, -18.0, -6.0 };

        for (int i = 0; i < 3; ++i)
        {
            Chain c(fs);
            const double A = std::pow(10.0, lv[i] / 20.0);
            const auto y = sineThrough(c, fs, 1000.0, A, 2 * second);
            sineDb[i] = toDb(rmsOf(y, second, 2 * second) / (A / std::sqrt(2.0)));
        }

        std::snprintf(text, sizeof text,
            "12. Makeup needed for pink noise at -18 dBFS RMS: %.2f dB (set: %.2f dB). With it, pink noise is %.2f dB from the input, and 1 kHz sines at -30, -18 and -6 dBFS are %.2f, %.2f and %.2f dB (want pink within 1 dB)",
            neededDb, simmerMakeupDb, pinkDb, sineDb[0], sineDb[1], sineDb[2]);
        report(text, std::abs(pinkDb) < 1.0);

        std::snprintf(text, sizeof text,
            "12b. On that pink noise the compressor's average reduction is %.2f dB (deepest %.2f dB) and Heat alone changes the RMS by %.2f dB",
            meanReduction, worstReduction, heatLossDb);
        report(text, true);
    }

    // 13. Cost: seconds of audio per second of work, one stereo instance (Heat counted twice).
    {
        Chain c(fs);
        const size_t n = 20 * second;
        double sum = 0;
        const auto t0 = std::chrono::steady_clock::now();

        for (size_t i = 0; i < n; ++i)
            sum += c.process(0.3 * std::sin(0.05 * static_cast<double>(i)));

        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::snprintf(text, sizeof text,
            "13. One channel, 20 s of audio in %.3f s: about %.2f%% of one core per stereo instance (checksum %.1f)", sec, 2.0 * 100.0 * sec / 20.0, sum);
        report(text, true);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
