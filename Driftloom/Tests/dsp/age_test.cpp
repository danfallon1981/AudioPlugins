#include "../../Source/Age.h"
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

struct Out { std::vector<float> l, r; };

// Runs a mono sine or other signal through the engine.
template <typename Gen>
static Out render(double knob, long samples, Gen input, bool oversampling = true, long sweepEvery = 0)
{
    AgeEngine e;
    e.prepare(fs);
    e.setKnob(knob);
    e.setOversampling(oversampling);
    e.reset();

    Out o;
    o.l.reserve(static_cast<size_t>(samples));
    o.r.reserve(static_cast<size_t>(samples));

    for (long n = 0; n < samples; ++n)
    {
        if (sweepEvery > 0)
            e.setKnob(-1.0 + 2.0 * static_cast<double>(n) / static_cast<double>(samples));

        float l = input(n, 0), r = input(n, 1);
        e.processStereo(l, r);
        o.l.push_back(l);
        o.r.push_back(r);
    }

    return o;
}

// Amplitude of a tone at an integer number of Hz, over 1 s starting at `from`.
static double toneAmplitude(const std::vector<float>& x, long from, double hz)
{
    std::complex<double> sum(0, 0);

    for (long n = 0; n < static_cast<long>(fs); ++n)
        sum += static_cast<double>(x[static_cast<size_t>(from + n)])
             * std::polar(1.0, -2.0 * pi * hz * static_cast<double>(n) / fs);

    return 2.0 * std::abs(sum) / fs;
}

static double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

static double sine(long n, double hz, double amp)
{
    return amp * std::sin(2.0 * pi * hz * static_cast<double>(n) / fs);
}

//==============================================================================
int main()
{
    char text[600];

    // 1. Mapping: anchors exact, smooth with the knob.
    {
        const auto n = ageMapping(-0.8), c = ageMapping(0.0), p = ageMapping(0.8);   // 80% of turn is the original far end
        const auto near = [](double a, double b) { return std::abs(a - b) <= 1e-9 * std::max(1.0, std::abs(b)); };
        const bool anchors = near(n.lowpassHz, 4500.0) && near(c.lowpassHz, 14000.0) && near(p.lowpassHz, 20000.0)
                          && near(n.width, 0.20) && near(c.width, 1.0) && near(p.width, 1.30)
                          && near(p.shelfDb, 3.0) && near(c.shelfDb, 0.0) && near(n.shelfDb, 0.0)
                          && near(n.drive, 2.2) && near(c.asymmetry, 0.055) && near(p.asymmetry, 0.18)
                          && near(n.softenDb, 4.0) && near(c.softenDb, 1.8) && near(p.softenDb, 0.5);
        double worst = 0, worstShelf = 0;

        for (double k = -1.0; k < 1.0; k += 0.001)
        {
            const auto a = ageMapping(k), b = ageMapping(k + 0.001);
            worst = std::max({ worst, std::abs(b.lowpassHz / a.lowpassHz - 1.0), std::abs(b.drive / a.drive - 1.0),
                               std::abs(b.asymmetry / a.asymmetry - 1.0) });
            // Width and softening reach 0 at the end of the headroom, so they are compared in absolute terms.
            worstShelf = std::max({ worstShelf, std::abs(b.shelfDb - a.shelfDb), std::abs(b.width - a.width), std::abs(b.softenDb - a.softenDb) });
        }

        std::snprintf(text, sizeof text,
            "1. Mapping anchors exact %d, largest change per 0.001 of knob %.2f%% (want under 1%%), shelf, width and softening %.4f (want under 0.01)",
            anchors, worst * 100.0, worstShelf);
        report(text, anchors && worst < 0.01 && worstShelf < 0.01);
    }

    // 2. The 2x half-band filter: flat, with the images rejected.
    {
        double worstFlat = 0;

        for (double hz : { 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 19000.0 })
        {
            HalfBand h;
            std::vector<float> y;

            for (long n = 0; n < static_cast<long>(2 * fs); ++n)
            {
                double e, o;
                h.up(sine(n, hz, 1.0), e, o);
                y.push_back(static_cast<float>(h.down(e, o)));
            }

            worstFlat = std::max(worstFlat, std::abs(db(toneAmplitude(y, static_cast<long>(fs), static_cast<int>(hz)))));
        }

        // Image of a 1 kHz tone at 96 kHz sits at 95 kHz and 97 kHz, which fold to 1 kHz mirror.
        // Measure the oversampled stream at 47 kHz (96 kHz minus 49 kHz is not used): use a 17 kHz tone
        // whose image at 96 - 17 = 79 kHz is above the oversampled Nyquist, so measure its alias at 31 kHz.
        HalfBand h;
        std::vector<double> stream;

        for (long n = 0; n < static_cast<long>(fs); ++n)
        {
            double e, o;
            h.up(sine(n, 17000.0, 1.0), e, o);
            stream.push_back(e);
            stream.push_back(o);
        }

        // Image of 17 kHz sampled at 48 kHz appears at 48 - 17 = 31 kHz in the 96 kHz stream.
        std::complex<double> sum(0, 0);

        for (size_t m = 0; m < stream.size(); ++m)
            sum += stream[m] * std::polar(1.0, -2.0 * pi * 31000.0 * static_cast<double>(m) / 96000.0);

        const double image = 2.0 * std::abs(sum) / static_cast<double>(stream.size());

        // Group delay at low frequency from an impulse.
        HalfBand g;
        double num = 0, den = 0;

        for (int n = 0; n < 200; ++n)
        {
            double e, o;
            g.up(n == 0 ? 1.0 : 0.0, e, o);
            const double y = g.down(e, o);
            num += y * n;
            den += y;
        }

        std::snprintf(text, sizeof text,
            "2. Half-band round trip: gain within %.4f dB from 100 Hz to 19 kHz (want under 0.02), image of a 17 kHz tone at 31 kHz is %.1f dB (want below -60), impulse centroid %.2f samples",
            worstFlat, db(image), num / den);
        report(text, worstFlat < 0.02 && db(image) < -60.0);
    }

    // 3. Frequency response with a small tone, so the saturation stays linear.
    {
        struct Row { double knob; const char* name; double edgeHz, edgeLo, edgeHi; };
        const Row rows[] = { { -0.8, "knob -80%", 4500, -4.0, -2.0 },
                             {  0.0, "knob 0%", 14000, -4.0, -2.0 },
                             {  0.8, "knob +80%", 20000, -4.5, -1.5 } };
        const double freqs[] = { 30, 100, 1000, 4500, 10000, 14000, 20000 };

        for (const auto& row : rows)
        {
            double gain[7];

            for (int i = 0; i < 7; ++i)
            {
                const double hz = freqs[i];
                const auto o = render(row.knob, static_cast<long>(3 * fs), [&](long n, int) { return static_cast<float>(sine(n, hz, 0.005)); });
                gain[i] = db(toneAmplitude(o.l, static_cast<long>(2 * fs), static_cast<int>(hz)) / 0.005);
            }

            double edge = 0;

            for (int i = 0; i < 7; ++i)
                if (freqs[i] == row.edgeHz)
                    edge = gain[i];

            std::snprintf(text, sizeof text,
                "3. Response at %-10s dB at 30, 100, 1k, 4.5k, 10k, 14k, 20k Hz: %+.2f %+.2f %+.2f %+.2f %+.2f %+.2f %+.2f; at the %.0f Hz edge %+.2f (want %.1f to %.1f)",
                row.name, gain[0], gain[1], gain[2], gain[3], gain[4], gain[5], gain[6], row.edgeHz, edge, row.edgeLo, row.edgeHi);

            bool ok = edge >= row.edgeLo && edge <= row.edgeHi && std::abs(gain[2]) < 0.35;

            if (row.knob > 0.5)
                ok = ok && gain[0] > 2.4 && gain[0] < 3.4;    // low shelf close to +3 dB at 30 Hz

            if (row.knob < 0.5)
                ok = ok && std::abs(gain[0]) < 0.3;           // no shelf at 7 or 12 o'clock

            report(text, ok);
        }
    }

    // 4. Harmonics of a 1 kHz sine at -18 dBFS and -6 dBFS.
    {
        struct Row { double knob; const char* name; double h2Lo, h2Hi; };
        const Row rows[] = { { -0.8, "knob -80%", 0.0045, 0.0080 }, { 0.0, "knob 0%", 0.0024, 0.0044 }, { 0.8, "knob +80%", 0.0080, 0.0150 } };

        for (const auto& row : rows)
        {
            for (double amp : { 0.125, 0.5 })
            {
                const auto o = render(row.knob, static_cast<long>(3 * fs), [&](long n, int) { return static_cast<float>(sine(n, 1000.0, amp)); });
                const double f1 = toneAmplitude(o.l, static_cast<long>(2 * fs), 1000);
                const double h2 = toneAmplitude(o.l, static_cast<long>(2 * fs), 2000) / f1;
                const double h3 = toneAmplitude(o.l, static_cast<long>(2 * fs), 3000) / f1;

                if (amp == 0.125)
                {
                    std::snprintf(text, sizeof text,
                        "4. Harmonics at %-10s, -18 dBFS: 2nd %.2f%% (want %.2f to %.2f), 3rd %.2f%%; at -6 dBFS: see next line",
                        row.name, h2 * 100.0, row.h2Lo * 100.0, row.h2Hi * 100.0, h3 * 100.0);
                    report(text, h2 >= row.h2Lo && h2 <= row.h2Hi);
                }
                else
                {
                    std::printf("   at -6 dBFS: 2nd %.2f%%, 3rd %.2f%%\n", h2 * 100.0, h3 * 100.0);
                }
            }
        }
    }

    // 5. Width: independent left and right noise, and a mono signal that must stay mono.
    {
        Rng rng(3);
        std::vector<float> inL, inR;

        for (long n = 0; n < static_cast<long>(4 * fs); ++n)
        {
            inL.push_back(static_cast<float>(0.02 * rng.gaussian()));
            inR.push_back(static_cast<float>(0.02 * rng.gaussian()));
        }

        const auto sideOverMid = [](const std::vector<float>& l, const std::vector<float>& r)
        {
            double m = 0, s = 0;

            for (size_t i = static_cast<size_t>(fs); i < l.size(); ++i)
            {
                const double mid = 0.5 * (static_cast<double>(l[i]) + r[i]);
                const double side = 0.5 * (static_cast<double>(l[i]) - r[i]);
                m += mid * mid;
                s += side * side;
            }

            return std::sqrt(s / m);
        };

        const double reference = sideOverMid(inL, inR);
        const struct { double knob; double want; double tol; } rows[] = { { -0.8, 0.20, 0.03 }, { 0.0, 1.0, 0.03 }, { 0.8, 1.30, 0.04 } };
        bool ok = true;
        double got[3];

        for (int i = 0; i < 3; ++i)
        {
            const auto o = render(rows[i].knob, static_cast<long>(4 * fs),
                                  [&](long n, int ch) { return ch == 0 ? inL[static_cast<size_t>(n)] : inR[static_cast<size_t>(n)]; });
            got[i] = sideOverMid(o.l, o.r) / reference;
            ok = ok && std::abs(got[i] - rows[i].want) <= rows[i].tol;
        }

        bool mono = true;

        for (double knob : { -1.0, -0.3, 0.0, 0.6, 1.0 })
        {
            const auto o = render(knob, static_cast<long>(2 * fs), [&](long n, int) { return static_cast<float>(sine(n, 440.0, 0.4)); });
            mono = mono && o.l == o.r;
        }

        std::snprintf(text, sizeof text,
            "5. Side-to-mid ratio against the input: %.3f, %.3f, %.3f at 7, 12 and 5 o'clock (want 0.20, 1.00, 1.30); a mono input stays exactly mono %d",
            got[0], got[1], got[2], mono);
        report(text, ok && mono);
    }

    // 6. Transient softening: a 300 Hz burst that starts from silence, 10 ms at the start against 10 ms later on.
    {
        const struct { double knob; const char* name; double lo, hi; } rows[] = {
            { -0.8, "knob -80%", -4.2, -1.5 }, { 0.0, "knob 0%", -2.1, -0.5 }, { 0.8, "knob +80%", -0.6, -0.05 } };

        double earlier = 0;
        bool ok = true;

        for (const auto& row : rows)
        {
            const long onset = static_cast<long>(fs);
            const auto o = render(row.knob, static_cast<long>(3 * fs),
                                  [&](long n, int) { return n >= onset ? static_cast<float>(sine(n - onset, 300.0, 0.05)) : 0.0f; });

            const auto rms = [&](long from, long length)
            {
                double s = 0;

                for (long i = from; i < from + length; ++i)
                    s += static_cast<double>(o.l[static_cast<size_t>(i)]) * o.l[static_cast<size_t>(i)];

                return std::sqrt(s / static_cast<double>(length));
            };

            // 3 cycles of 300 Hz is 480 samples.
            const double start = rms(onset, 480), later = rms(onset + 24000, 480);
            const double dip = db(start / later);

            std::snprintf(text, sizeof text,
                "6. Transient softening at %-10s: first 10 ms is %.2f dB against steady state (want %.1f to %.2f)", row.name, dip, row.lo, row.hi);
            report(text, dip >= row.lo && dip <= row.hi);
            ok = ok && dip < earlier + 1e-9 + 1.0;
            earlier = dip;
        }

        // A steady bass note must not be modulated by the softener. Small tone, so saturation stays low.
        double h3Worst = -200;

        for (double knob : { -1.0, 0.0, 1.0 })
        {
            const auto o = render(knob, static_cast<long>(4 * fs), [&](long n, int) { return static_cast<float>(sine(n, 100.0, 0.02)); });
            const double f1 = toneAmplitude(o.l, static_cast<long>(3 * fs), 100);
            const double h3 = toneAmplitude(o.l, static_cast<long>(3 * fs), 300) / f1;
            const double h2 = toneAmplitude(o.l, static_cast<long>(3 * fs), 200) / f1;
            h3Worst = std::max(h3Worst, db(h3));
            std::printf("   steady 100 Hz at %+.0f: 2nd %.1f dB, 3rd %.1f dB\n", knob, db(h2), db(h3));
        }

        std::snprintf(text, sizeof text,
            "6b. Steady 100 Hz tone: worst 3rd harmonic %.1f dB (want below -55, so the softener adds no bass distortion)", h3Worst);
        report(text, h3Worst < -55.0);
    }

    // 6c. Headroom: the last fifth of the knob goes a little further. Width reaches mono at the narrow end.
    {
        const auto at = [&](double knob)
        {
            struct R { double gain30, edgeGain; double side; } r {};
            const double edge = knob < 0 ? 3300.0 : 21000.0;

            const auto low = render(knob, static_cast<long>(3 * fs), [&](long n, int) { return static_cast<float>(sine(n, 30.0, 0.005)); });
            r.gain30 = db(toneAmplitude(low.l, static_cast<long>(2 * fs), 30) / 0.005);

            const auto hi = render(knob, static_cast<long>(3 * fs), [&](long n, int) { return static_cast<float>(sine(n, edge, 0.005)); });
            r.edgeGain = db(toneAmplitude(hi.l, static_cast<long>(2 * fs), static_cast<int>(edge)) / 0.005);

            // Side signal: left minus right for independent noise.
            Rng rng(3);
            const auto w = render(knob, static_cast<long>(2 * fs), [&](long, int ch) { (void) ch; return static_cast<float>(0.02 * rng.gaussian()); });
            double m = 0, sd = 0;

            for (size_t i = static_cast<size_t>(fs); i < w.l.size(); ++i)
            {
                m += 0.25 * (static_cast<double>(w.l[i]) + w.r[i]) * (static_cast<double>(w.l[i]) + w.r[i]);
                sd += 0.25 * (static_cast<double>(w.l[i]) - w.r[i]) * (static_cast<double>(w.l[i]) - w.r[i]);
            }

            r.side = std::sqrt(sd / m);
            return r;
        };

        const auto neg = at(-1.0), pos = at(1.0);
        std::snprintf(text, sizeof text,
            "6c. Headroom. At knob -100%%: gain at 3.3 kHz %.1f dB (-3 dB point has moved down to about 3.3 kHz, want -4 to -2), side-to-mid %.3f (want under 0.03, mono). At +100%%: shelf at 30 Hz %+.2f dB (want 3.3 to 4.2), side-to-mid %.2f of independent noise (want 1.1 to 1.7)",
            neg.edgeGain, neg.side, pos.gain30, pos.side);
        report(text, neg.edgeGain > -4.0 && neg.edgeGain < -2.0 && neg.side < 0.03 && pos.gain30 > 3.3 && pos.gain30 < 4.2 && pos.side > 1.1 && pos.side < 1.7);
    }

    // 7. Silence in gives exactly silence out.
    {
        bool silent = true;

        for (double knob : { -1.0, -0.4, 0.0, 0.4, 1.0 })
        {
            const auto o = render(knob, static_cast<long>(10 * fs), [](long, int) { return 0.0f; });

            for (size_t i = 0; i < o.l.size(); ++i)
                silent = silent && o.l[i] == 0.0f && o.r[i] == 0.0f;
        }

        report("7. Silence in gives exactly silence out at five knob positions", silent);
    }

    // 8. Oversampling prevents aliasing: a 9 kHz tone at -6 dBFS has its 3rd harmonic at 27 kHz, which would fold to 21 kHz.
    {
        const auto level21 = [&](bool oversample)
        {
            const auto o = render(0.8, static_cast<long>(3 * fs), [&](long n, int) { return static_cast<float>(sine(n, 9000.0, 0.5)); }, oversample);
            return db(toneAmplitude(o.l, static_cast<long>(2 * fs), 21000) / toneAmplitude(o.l, static_cast<long>(2 * fs), 9000));
        };

        const double with = level21(true), without = level21(false);
        std::snprintf(text, sizeof text,
            "8. Alias of the 3rd harmonic at 21 kHz, at knob +80%%: %.1f dB with 2x oversampling, %.1f dB without (want at least 25 dB lower)", with, without);
        report(text, without - with >= 25.0);
    }

    // 9. Stability: full-scale noise for 60 s at three settings.
    {
        bool finite = true;
        double peak = 0;

        for (double knob : { -1.0, 0.0, 1.0 })
        {
            Rng rng(11);
            AgeEngine e;
            e.prepare(fs);
            e.setKnob(knob);
            e.reset();

            for (long n = 0; n < static_cast<long>(60 * fs); ++n)
            {
                float l = static_cast<float>(2.0 * rng.uniform() - 1.0), r = static_cast<float>(2.0 * rng.uniform() - 1.0);
                e.processStereo(l, r);
                finite = finite && std::isfinite(l) && std::isfinite(r);
                peak = std::max({ peak, static_cast<double>(std::abs(l)), static_cast<double>(std::abs(r)) });
            }
        }

        std::snprintf(text, sizeof text,
            "9. Full-scale noise at three settings, 3 x 60 s: all finite %d, peak %.2f (want under 4; the plugin soft-clips its output)", finite, peak);
        report(text, finite && peak < 4.0);
    }

    // 10. No clicks while the knob sweeps from 7 to 5 o'clock, using a small sine so the saturation stays linear.
    {
        const auto o = render(0.0, static_cast<long>(30 * fs), [&](long n, int) { return static_cast<float>(sine(n, 1000.0, 0.01)); }, true, 1);
        const double w = 2.0 * pi * 1000.0 / fs;
        double worst = 0;

        for (size_t n = 48000; n + 1 < o.l.size(); ++n)
            worst = std::max(worst, std::abs(static_cast<double>(o.l[n + 1]) - 2.0 * o.l[n] + o.l[n - 1] + w * w * o.l[n]));

        const double ratio = worst / (0.01 * w * w);
        std::snprintf(text, sizeof text,
            "10. Largest residual of x'' + w^2 x during a 30 s sweep, against the sine's own curvature: %.2f%% (want under 5%%)", ratio * 100.0);
        report(text, ratio < 0.05);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
