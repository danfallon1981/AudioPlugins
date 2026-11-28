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

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

//==============================================================================
// Pitch of a 1 kHz sine through the engine, measured by IQ demodulation.
struct Measure
{
    double rms = 0, p999 = 0, maxAbs = 0, mean = 0, rateRms = 0;
    std::vector<double> track100;   // 100 Hz pitch track in cents
};

static Measure measure(double fs, double knob, double seconds, double warmup, std::uint64_t seed)
{
    WanderEngine engine;
    engine.prepare(fs, seed);
    engine.setKnob(knob);

    const double f0 = 1000.0;
    const int decimation = static_cast<int>(std::lround(fs / 1000.0));
    const double decDt = static_cast<double>(decimation) / fs;
    const double w0 = 2.0 * pi * f0 / fs;
    const double lpCoef = 1.0 - std::exp(-2.0 * pi * 100.0 / fs);

    std::complex<double> lp[4] {};
    std::complex<double> previous(1.0, 0.0);
    std::vector<double> track;
    track.reserve(static_cast<size_t>(seconds * 1000.0) + 10);

    const long total = static_cast<long>((seconds + warmup) * fs);
    const long skip = static_cast<long>(warmup * fs);

    for (long n = 0; n < total; ++n)
    {
        float l = 0.5f * static_cast<float>(std::sin(w0 * static_cast<double>(n)));
        float r = l;
        engine.processStereo(l, r);

        const std::complex<double> mixed =
            static_cast<double>(l) * std::polar(1.0, -w0 * static_cast<double>(n));

        std::complex<double> v = mixed;

        for (auto& stage : lp)
        {
            stage += lpCoef * (v - stage);
            v = stage;
        }

        if (n % decimation == 0 && n > skip)
        {
            const double dphi = std::arg(v * std::conj(previous));
            const double fInst = f0 + dphi / (2.0 * pi * decDt);
            track.push_back(1200.0 * std::log2(fInst / f0));
        }

        if (n % decimation == 0)
            previous = v;
    }

    Measure m;
    double sum = 0, sq = 0;

    for (double c : track)
    {
        sum += c;
        sq += c * c;
        m.maxAbs = std::max(m.maxAbs, std::abs(c));
    }

    const double count = static_cast<double>(track.size());
    m.mean = sum / count;
    m.rms = std::sqrt(sq / count - m.mean * m.mean);

    std::vector<double> magnitudes;
    magnitudes.reserve(track.size());

    for (double c : track)
        magnitudes.push_back(std::abs(c - m.mean));

    const size_t index = static_cast<size_t>(0.999 * (count - 1.0));
    std::nth_element(magnitudes.begin(), magnitudes.begin() + static_cast<long>(index), magnitudes.end());
    m.p999 = magnitudes[index];

    // Rate of change of the pitch, low-passed at 20 Hz, in cents per second.
    {
        const double c20 = 1.0 - std::exp(-2.0 * pi * 20.0 / 1000.0);
        double s[4] {};
        double last = 0;
        double dsq = 0;
        long dn = 0;

        for (size_t i = 0; i < track.size(); ++i)
        {
            double v = track[i];

            for (auto& st : s)
            {
                st += c20 * (v - st);
                v = st;
            }

            if (i > 100)
            {
                const double d = (v - last) * 1000.0;
                dsq += d * d;
                ++dn;
            }

            last = v;
        }

        m.rateRms = std::sqrt(dsq / static_cast<double>(dn));
    }

    for (size_t i = 0; i + 10 <= track.size(); i += 10)
    {
        double a = 0;

        for (size_t j = 0; j < 10; ++j)
            a += track[i + j];

        m.track100.push_back(a / 10.0);
    }

    return m;
}

//==============================================================================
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

// Largest ratio of a spectral bin to the average of its neighbours, using
// Welch averaging. Noise gives small ratios. A periodic component gives a
// large one. Bins below minHz are skipped because the spectrum is steep there.
static double strongestPeakRatio(const std::vector<double>& x, double rate, double minHz, double* atHz)
{
    const size_t segment = 8192, hop = segment / 2;
    std::vector<double> psd(segment / 2, 0.0);
    int count = 0;

    for (size_t start = 0; start + segment <= x.size(); start += hop)
    {
        std::vector<std::complex<double>> a(segment);
        double mean = 0;

        for (size_t i = 0; i < segment; ++i)
            mean += x[start + i];

        mean /= static_cast<double>(segment);

        for (size_t i = 0; i < segment; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(i) / static_cast<double>(segment));
            a[i] = (x[start + i] - mean) * w;
        }

        fft(a);

        for (size_t k = 0; k < segment / 2; ++k)
            psd[k] += std::norm(a[k]);

        ++count;
    }

    const double binHz = rate / static_cast<double>(segment);
    const size_t first = static_cast<size_t>(minHz / binHz) + 12;
    double best = 0;

    for (size_t k = first; k < segment / 2 - 12; ++k)
    {
        double neighbours = 0;
        int used = 0;

        for (int d = -10; d <= 10; ++d)
        {
            if (std::abs(d) <= 2)
                continue;

            neighbours += psd[static_cast<size_t>(static_cast<long>(k) + d)];
            ++used;
        }

        const double ratio = psd[k] / (neighbours / used);

        if (ratio > best)
        {
            best = ratio;
            *atHz = static_cast<double>(k) * binHz;
        }
    }

    return best;
}

//==============================================================================
int main()
{
    char text[400];
    const double fs = 48000.0;

    // 1. Mapping: anchors are exact, and it changes smoothly with the knob.
    {
        const auto n = wanderMapping(-0.8), c = wanderMapping(0.0), p = wanderMapping(0.8);   // 80% of turn is the original far end
        const bool anchors = n.wowHz == 0.08 && c.wowHz == 0.70 && p.wowHz == 2.00
                          && std::abs(c.wowCents - 2.295) < 1e-9 && std::abs(n.wowCents - 5.13) < 1e-9 && std::abs(p.wowCents - 4.9275) < 1e-9;

        double worst = 0;

        for (double k = -1.0; k < 1.0; k += 0.001)
        {
            const auto a = wanderMapping(k), b = wanderMapping(k + 0.001);
            worst = std::max({ worst, std::abs(b.wowHz / a.wowHz - 1.0),
                               std::abs(b.wowCents / a.wowCents - 1.0),
                               std::abs(b.driftCents / a.driftCents - 1.0),
                               std::abs(b.flutterCents / a.flutterCents - 1.0) });
        }

        std::snprintf(text, sizeof text,
            "1. Mapping anchors exact %d, largest change per 0.001 of knob %.2f%% (want under 1%%)",
            anchors, worst * 100.0);
        report(text, anchors && worst < 0.01);
    }

    // 2. The delay offset never leaves its cap, over simulated hours.
    {
        bool ok = true;
        double allMax = 0;
        double worstMean = 0;

        for (int mode = 0; mode < 4; ++mode)
        {
            WanderMotion m;
            m.prepare(fs, 100 + static_cast<std::uint64_t>(mode));

            const double knobs[3] = { -1.0, 0.0, 1.0 };

            if (mode < 3)
                m.setKnob(knobs[mode]);

            Rng jump(77);
            double peak = 0, sum = 0;
            const long steps = static_cast<long>(3600.0 / m.stepDuration());

            for (long i = 0; i < steps; ++i)
            {
                // Mode 3: the knob jumps to a random place every 5 s.
                if (mode == 3 && i % static_cast<long>(5.0 / m.stepDuration()) == 0)
                    m.setKnob(jump.uniform() * 2.0 - 1.0);

                const double o = m.step();
                peak = std::max(peak, std::abs(o));
                sum += o;
            }

            allMax = std::max(allMax, peak);
            worstMean = std::max(worstMean, std::abs(sum / static_cast<double>(steps)));
            ok = ok && peak < wanderMaxExcursionSeconds;
        }

        std::snprintf(text, sizeof text,
            "2. Four simulated hours (three fixed knobs, one with random jumps): largest offset %.2f ms (cap 30.00), worst mean offset %.2f ms (want under 5)",
            allMax * 1000.0, worstMean * 1000.0);
        report(text, ok && worstMean < 0.005);
    }

    // 3. Pitch through the real engine. 600 s per setting after 60 s of warm-up.
    struct Case { double knob; const char* name; double rmsLo, rmsHi, p999Max; };
    const Case cases[] = {
        { -0.8, "knob -80%", 2.9, 4.6, 16.0 },
        { -knobFor(0.6), "knob -45%", 2.2, 4.0, 14.0 },
        {  0.0, "knob 0%", 1.8, 2.7, 8.2 },
        {  knobFor(0.6), "knob +45%", 2.6, 4.4, 15.0 },
        {  0.8, "knob +80%", 3.9, 5.2, 18.0 },
    };

    std::vector<Measure> results;

    for (const auto& c : cases)
    {
        const Measure m = measure(fs, c.knob, 600.0, 60.0, 2024);
        results.push_back(m);

        std::snprintf(text, sizeof text,
            "3. Pitch at %-10s: RMS %.2f cents (want %.1f to %.1f), 99.9%% %.2f (want under %.0f), max %.2f, mean %+.3f",
            c.name, m.rms, c.rmsLo, c.rmsHi, m.p999, c.p999Max, m.maxAbs, m.mean);
        report(text, m.rms >= c.rmsLo && m.rms <= c.rmsHi && m.p999 <= c.p999Max);
    }

    // 3b. Headroom: the last fifth of the knob goes a little further, and stays bounded.
    std::vector<Measure> headroom;

    {
        for (double knob : { -1.0, 1.0 })
        {
            const Measure m = measure(fs, knob, 600.0, 60.0, 2024);
            headroom.push_back(m);
            const Measure& at80 = results[knob < 0 ? 0 : 4];

            // The slow, wide movement at the negative end is already near the 30 ms delay cap,
            // so extra weight there is absorbed by the cap and the pitch spread barely moves.
            const double lowest = knob < 0 ? 0.97 : 1.05;

            std::snprintf(text, sizeof text,
                "3b. Pitch at knob %+.0f%% (headroom): RMS %.2f cents against %.2f at 80%% (want %.2f to 1.35 times; at -100%% the 30 ms delay cap holds it back), 99.9%% %.2f against %.2f (want under 1.4 times), mean %+.3f",
                knob * 100.0, m.rms, at80.rms, lowest, m.p999, at80.p999, m.mean);
            report(text, m.rms > lowest * at80.rms && m.rms < 1.35 * at80.rms && m.p999 < 1.4 * at80.p999);
        }
    }

    // 4. Mean pitch over 600 s is bounded by the delay cap: 2 x 30 ms / 600 s.
    {
        const double bound = 1731.234 * 2.0 * wanderMaxExcursionSeconds / 600.0;
        double worst = 0;

        for (const auto& m : results)
            worst = std::max(worst, std::abs(m.mean));

        for (const auto& m : headroom)
            worst = std::max(worst, std::abs(m.mean));

        std::snprintf(text, sizeof text,
            "4. Mean pitch over 600 s: worst %.3f cents, hard bound %.3f cents (want worst under bound plus 0.03 for measurement)",
            worst, bound);
        report(text, worst < bound + 0.03);
    }

    // 5. No periodic component in the pitch movement.
    {
        bool ok = true;
        const size_t indices[3] = { 0, 2, 4 };

        for (size_t idx : indices)
        {
            double hz = 0;
            const double ratio = strongestPeakRatio(results[idx].track100, 100.0, 0.1, &hz);

            std::snprintf(text, sizeof text,
                "5. Strongest spectral peak vs its neighbours at %-10s: %.2fx at %.2f Hz (want under 4x)",
                cases[idx].name, ratio, hz);
            report(text, ratio < 4.0);
            ok = ok && ratio < 4.0;
        }
    }

    // 6. Movement is slower at 7 o'clock and livelier at 5 o'clock.
    {
        const double a = results[0].rateRms, b = results[2].rateRms, c = results[4].rateRms;
        std::snprintf(text, sizeof text,
            "6. Rate of pitch change (cents per second, 20 Hz low-pass): 7 o'clock %.1f, 12 o'clock %.1f, 5 o'clock %.1f (want rising)",
            a, b, c);
        report(text, a < b && b < c);
    }

    // 7. No clicks: the output sine never steps faster than the ideal sine plus a small allowance.
    {
        double worstRatio = 0;

        for (double knob : { -1.0, 0.0, 1.0 })
        {
            WanderEngine e;
            e.prepare(fs, 5);
            e.setKnob(knob);

            const double w = 2.0 * pi * 1000.0 / fs;
            float previous = 0;
            double maxStep = 0;

            for (long n = 0; n < 48000L * 120; ++n)
            {
                float l = 0.5f * static_cast<float>(std::sin(w * static_cast<double>(n)));
                float r = l;
                e.processStereo(l, r);

                if (n > 3000)
                    maxStep = std::max(maxStep, static_cast<double>(std::abs(l - previous)));

                previous = l;
            }

            worstRatio = std::max(worstRatio, maxStep / (0.5 * w));
        }

        std::snprintf(text, sizeof text,
            "7. Largest sample-to-sample step against the ideal 1 kHz sine: %.3fx (want under 1.03x)", worstRatio);
        report(text, worstRatio < 1.03);
    }

    // 8. Latency: an impulse comes out exactly baseDelay samples later at start-up.
    {
        bool ok = true;
        double worst = 0;

        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            WanderEngine e;
            e.prepare(rate, 1);
            e.setKnob(0.0);
            e.setMotionScale(0.0);

            const int latency = e.latencySamples();
            const int at = 200;
            double centroidNum = 0, centroidDen = 0;

            for (int n = 0; n < latency + 600; ++n)
            {
                float l = n == at ? 1.0f : 0.0f, r = l;
                e.processStereo(l, r);

                if (n > latency - 20)
                {
                    centroidNum += l * n;
                    centroidDen += l;
                }
            }

            const double position = centroidNum / centroidDen - at;
            worst = std::max(worst, std::abs(position - latency));
            ok = ok && std::abs(position - latency) < 0.05
                    && latency == static_cast<int>(std::lround(0.032 * rate));
        }

        std::snprintf(text, sizeof text,
            "8. With movement frozen, impulse delay equals the reported latency at 44.1, 48 and 96 kHz: worst error %.4f samples (want under 0.05)", worst);
        report(text, ok);
    }

    // 9. Repeatability: same seed gives identical output, a different seed does not.
    {
        const auto render = [&](std::uint64_t seed)
        {
            WanderEngine e;
            e.prepare(fs, seed);
            e.setKnob(0.8);
            std::vector<float> out;

            for (int n = 0; n < 96000; ++n)
            {
                float l = 0.5f * static_cast<float>(std::sin(0.13 * n)), r = l;
                e.processStereo(l, r);
                out.push_back(l);
            }

            return out;
        };

        const auto a = render(1), b = render(1), c = render(2);
        report("9. Same seed repeats exactly, a different seed gives different output", a == b && a != c);
    }

    // 10. Sample rate: pitch at 12 o'clock is about the same at 44.1 and 96 kHz.
    {
        const Measure a = measure(44100.0, 0.0, 300.0, 60.0, 8);
        const Measure b = measure(96000.0, 0.0, 300.0, 60.0, 8);
        std::snprintf(text, sizeof text,
            "10. Pitch RMS at 12 o'clock: 44.1 kHz %.2f cents, 96 kHz %.2f cents (want within 25%%)", a.rms, b.rms);
        report(text, std::abs(a.rms - b.rms) / std::max(a.rms, b.rms) < 0.25);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
