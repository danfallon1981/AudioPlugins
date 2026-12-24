// Tests for Chains.h: Orbit and Complexity mappings, the band-pass bank, chain levels, chain times, and the
// five-chain bank as a whole. Standard library only.
// Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/Chains.h"
#include <cstdio>
#include <random>

using namespace fluxion;

static int fails = 0;

static void check(const char* label, bool ok, const char* detail = "")
{
    std::printf("%-70s %s %s\n", label, ok ? "OK  " : "FAIL", detail);

    if (! ok)
        ++fails;
}

static bool near(double a, double b, double tolerance = 1.0e-9) { return std::abs(a - b) <= tolerance; }

static const double kPi = 3.14159265358979323846;
static const double fs = 48000.0;

// Steady-state gain of a band-pass at a frequency, in dB.
static double gainDb(double centre, double q, double hz)
{
    BandPass band;
    band.set(centre, q, fs);
    double peak = 0.0;

    for (long n = 0; n < 48000; ++n)
    {
        const float x = static_cast<float>(std::sin(2.0 * kPi * hz * static_cast<double>(n) / fs));
        const float y = band.process(0, x);

        if (n > 24000)
            peak = std::max(peak, static_cast<double>(std::abs(y)));
    }

    return 20.0 * std::log10(std::max(peak, 1.0e-12));
}

// Power at one frequency over a window (Goertzel, no window function).
static double power(const std::vector<float>& x, long from, long length, double hz)
{
    double re = 0.0, im = 0.0;

    for (long n = 0; n < length; ++n)
    {
        const double phase = 2.0 * kPi * hz * static_cast<double>(n) / fs;
        re += x[static_cast<size_t>(from + n)] * std::cos(phase);
        im -= x[static_cast<size_t>(from + n)] * std::sin(phase);
    }

    return re * re + im * im;
}

static double energy(const std::vector<float>& x, long from, long length)
{
    double e = 0.0;

    for (long n = 0; n < length; ++n)
        e += static_cast<double>(x[static_cast<size_t>(from + n)]) * x[static_cast<size_t>(from + n)];

    return e;
}

// Puts an impulse through the bank (no feedback) and returns the left output.
static std::vector<float> impulseResponse(double orbitKnob, double complexityKnob, double baseMs, long length)
{
    ChainBank bank;
    bank.prepare(fs);

    const int side = complexityKnob >= 0.5 ? 1 : -1;
    bank.setControls(orbitHz(orbitKnob), complexityDistance(complexityKnob));
    bank.setTiming(baseMs, side, false);

    std::vector<float> out(static_cast<size_t>(length));

    for (long n = 0; n < length; ++n)
    {
        float wl, wr;
        bank.process(n == 0 ? 0.5f : 0.0f, n == 0 ? 0.5f : 0.0f, 0.0f, wl, wr);
        out[static_cast<size_t>(n)] = wl;
    }

    return out;
}

int main()
{
    char text[320];

    // 1. Orbit: 250 Hz, 1000 Hz at 12 o'clock, 4000 Hz, rising steadily, one octave per quarter turn.
    {
        bool ok = near(orbitHz(0.0), 250.0, 1.0e-9) && near(orbitHz(0.5), 1000.0, 1.0e-9) && near(orbitHz(1.0), 4000.0, 1.0e-9)
               && near(orbitHz(0.25), 500.0, 1.0e-9) && near(orbitHz(0.75), 2000.0, 1.0e-9);
        double previous = 0.0;

        for (int k = 0; k <= 1000; ++k)
        {
            const double hz = orbitHz(k / 1000.0);
            ok = ok && hz > previous;
            previous = hz;
        }

        check("1. Orbit 250 / 500 / 1000 / 2000 / 4000 Hz at 0, 25, 50, 75, 100%", ok);
    }

    // 2. Complexity distance.
    {
        bool ok = near(complexityDistance(0.5), 0.0) && near(complexityDistance(0.0), 1.0) && near(complexityDistance(1.0), 1.0)
               && near(complexityDistance(0.25), 0.5) && near(complexityDistance(0.75), 0.5);

        for (int k = 0; k <= 100; ++k)
            ok = ok && near(complexityDistance(0.5 - k / 200.0), complexityDistance(0.5 + k / 200.0), 1.0e-12);

        check("2. Complexity distance: 0 at centre, 1 at both ends, symmetric", ok);
    }

    // 3. The octave table from the concepts document.
    {
        const double centres[3] = { 500.0, 1000.0, 2000.0 };
        const double expected[3][5] = {
            { 500, 250, 1000, 125, 2000 },          // central, secondary low, secondary high, tertiary low, tertiary high
            { 1000, 500, 2000, 250, 4000 },
            { 2000, 1000, 4000, 500, 8000 }
        };

        bool ok = true;

        for (int row = 0; row < 3; ++row)
            for (int chain = 0; chain < numChains; ++chain)
                ok = ok && near(chainHz(chain, centres[row], fs), expected[row][chain]);

        // Nothing goes above 0.45 of the sample rate.
        ok = ok && near(chainHz(4, 4000.0, 32000.0), 14400.0) && near(chainHz(4, 4000.0, 48000.0), 16000.0);

        check("3. chain centres: 500/1000/2000 Hz tables, clamped below Nyquist", ok);
    }

    // 4. Levels.
    {
        const double sec = std::pow(10.0, -4.0 / 20.0), ter = std::pow(10.0, -8.0 / 20.0);
        bool ok = true;

        for (int chain = 0; chain < numChains; ++chain)
        {
            const int tier = std::abs(chainOctave[chain]);
            ok = ok && (tier == 0 ? chainLevel(chain, 0.0) == 1.0 : chainLevel(chain, 0.0) == 0.0);
        }

        // At c = 0.5 the secondary chains are complete and the tertiary chains have not begun.
        ok = ok && near(chainLevel(1, 0.5), sec) && near(chainLevel(2, 0.5), sec) && chainLevel(3, 0.5) == 0.0 && chainLevel(4, 0.5) == 0.0;
        // At the ends everything is complete: secondary -4 dB, tertiary -8 dB, central 0 dB.
        ok = ok && near(chainLevel(0, 1.0), 1.0) && near(chainLevel(1, 1.0), sec) && near(chainLevel(3, 1.0), ter) && near(chainLevel(4, 1.0), ter);
        // Halfway through each fade, half the level.
        ok = ok && near(chainLevel(1, 0.25), 0.5 * sec) && near(chainLevel(3, 0.75), 0.5 * ter);

        // Smooth: no step above 0.004 per 0.001 of travel, and never falling.
        double worstStep = 0.0;

        for (int chain = 1; chain < numChains; ++chain)
            for (int k = 1; k <= 1000; ++k)
            {
                const double step = chainLevel(chain, k / 1000.0) - chainLevel(chain, (k - 1) / 1000.0);
                worstStep = std::max(worstStep, step);
                ok = ok && step >= 0.0;
            }

        std::snprintf(text, sizeof text, "(largest step %.4f per 0.001)", worstStep);
        check("4. levels: 0 at centre, -4 dB and -8 dB at the ends, no thresholds", ok && worstStep < 0.004, text);
    }

    // 5. Q and make-up.
    {
        bool ok = near(bandQ(0.0), 0.3) && near(bandQ(1.0), 4.0) && near(qMakeup(0.3), 1.0);
        double previous = 0.0;

        for (int k = 0; k <= 1000; ++k)
        {
            ok = ok && bandQ(k / 1000.0) > previous;
            previous = bandQ(k / 1000.0);
        }

        std::snprintf(text, sizeof text, "(make-up at the ends %.2f dB)", 20.0 * std::log10(qMakeup(4.0)));
        check("5. Q is 0.3 at 12 o'clock and 4.0 at the ends; make-up 0 dB at centre", ok, text);
    }

    // 6. The band-pass: unit gain at centre, the broad shape from the design, a narrow band at Q 4.
    {
        const double atCentre = gainDb(1000.0, 0.3, 1000.0);
        const double at100 = gainDb(1000.0, 0.3, 100.0);
        const double at8k = gainDb(1000.0, 0.3, 8000.0);

        // Analogue figures from the concepts: -9.9 dB at 100 Hz and -8.2 dB at 8 kHz. The digital filter
        // is pre-warped at its centre, so the far end is allowed to differ a little.
        bool ok = std::abs(atCentre) < 0.05 && std::abs(at100 - (-9.9)) < 0.3 && std::abs(at8k - (-8.2)) < 1.5;

        std::snprintf(text, sizeof text, "(centre %.2f, 100 Hz %.2f, 8 kHz %.2f dB)", atCentre, at100, at8k);
        check("6. Q 0.3 at 1 kHz: 0 dB at centre, about -9.9 at 100 Hz, -8.2 at 8 kHz", ok, text);

        // Q 4: the -3 dB points sit fc x (sqrt(1 + 1/(2Q)^2) -/+ 1/(2Q)) either side.
        const double half = 1.0 / (2.0 * 4.0);
        const double lowEdge = 1000.0 * (std::sqrt(1.0 + half * half) - half);
        const double highEdge = 1000.0 * (std::sqrt(1.0 + half * half) + half);

        const double low3 = gainDb(1000.0, 4.0, lowEdge), high3 = gainDb(1000.0, 4.0, highEdge);
        std::snprintf(text, sizeof text, "(edges %.0f and %.0f Hz: %.2f and %.2f dB)", lowEdge, highEdge, low3, high3);
        check("   Q 4 at 1 kHz: -3 dB at the two band edges", std::abs(low3 + 3.0) < 0.35 && std::abs(high3 + 3.0) < 0.35, text);
    }

    // 7. Chain times: the concepts document's example, 1/8 base on both sides, and folding.
    {
        const double base = 250.0;       // 1/8 at 120 BPM
        // Right: terH 1/32, secH 1/16, central 1/8, secL 1/4, terL 1/2.
        const bool right = near(chainDelayMs(4, base, +1), 62.5) && near(chainDelayMs(2, base, +1), 125.0)
                        && near(chainDelayMs(0, base, +1), 250.0) && near(chainDelayMs(1, base, +1), 500.0)
                        && near(chainDelayMs(3, base, +1), 1000.0);
        // Left: the relation reverses.
        const bool left = near(chainDelayMs(4, base, -1), 1000.0) && near(chainDelayMs(2, base, -1), 500.0)
                       && near(chainDelayMs(0, base, -1), 250.0) && near(chainDelayMs(1, base, -1), 125.0)
                       && near(chainDelayMs(3, base, -1), 62.5);
        // Four bars at 120 BPM is 8000 ms. Times 4 is 32 s, which folds to 16 s.
        const bool folded = near(chainDelayMs(4, 8000.0, -1), 16000.0) && near(chainDelayMs(2, 8000.0, -1), 16000.0)
                         && near(chainDelayMs(3, 8000.0, +1), 16000.0);

        check("7. chain times: 1/32 to 1/2 on the right, reversed on the left, folded at 16 s", right && left && folded);
    }

    // 8. At 12 o'clock only the central chain sounds, and exactly nothing else.
    {
        const double baseMs = 500.0;
        const long d = 24000;
        const auto out = impulseResponse(0.5, 0.5, baseMs, 4 * d);

        long first = -1;

        for (long n = 0; n < static_cast<long>(out.size()); ++n)
            if (out[static_cast<size_t>(n)] != 0.0f)
            {
                first = n;
                break;
            }

        // Past the central echo (it rings for well under 4000 samples) nothing at all.
        const bool silentAfter = energy(out, d + 6000, 4 * d - d - 6000) == 0.0;
        const bool silentBefore = first == d;

        std::snprintf(text, sizeof text, "(first sound at %ld, want %ld)", first, d);
        check("8. Complexity at centre: one echo at the Grid time, nothing else", silentBefore && silentAfter, text);
    }

    // 9. The chains arrive at the right times, on both sides, at 50% and 100% of the Complexity travel.
    {
        const long d = 24000;          // 500 ms
        const long window = 6000;
        bool ok = true;
        std::string log;

        struct Case { double complexity; std::vector<int> present; };

        // Right side, c = 0.5: secondary chains only. Right side, c = 1: all five.
        const Case right50 { 0.75, { 1, 2, 0 } };      // D/2 (high), D (central), 2D (low)
        const Case right100 { 1.0, { 0, 1, 2, 3, 4 } };

        for (const auto& c : { right50, right100 })
        {
            const auto out = impulseResponse(0.5, c.complexity, 500.0, 4 * d + 4 * d);

            // Windows at D/4, D/2, D, 2D, 4D after the start.
            const long times[5] = { d / 4, d / 2, d, 2 * d, 4 * d };

            for (int w = 0; w < 5; ++w)
            {
                const double e = energy(out, times[w], window);
                const bool shouldSound = (c.complexity == 1.0) || (w == 1 || w == 2 || w == 3);
                ok = ok && (shouldSound ? e > 1.0e-6 : e == 0.0);
                log += (e > 0.0 ? "1" : "0");
            }

            log += " ";
        }

        std::snprintf(text, sizeof text, "(windows at D/4, D/2, D, 2D, 4D: %s)", log.c_str());
        check("9. right side: three echoes at 75% travel, five at the end, none elsewhere", ok, text);
    }

    // 10. Direction of the timing: on the right the fast echo is the high band, on the left it is the low band.
    {
        const long d = 24000;
        const long length = 4 * d + 12000;
        const auto right = impulseResponse(0.5, 1.0, 500.0, length);
        const auto left = impulseResponse(0.5, 0.0, 500.0, length);

        auto ratio = [&](const std::vector<float>& x, long at)
        {
            return 10.0 * std::log10(power(x, at, 4096, 4000.0) / std::max(1.0e-30, power(x, at, 4096, 250.0)));
        };

        const double rightFast = ratio(right, d / 4), rightSlow = ratio(right, 4 * d);
        const double leftFast = ratio(left, d / 4), leftSlow = ratio(left, 4 * d);

        const bool ok = rightFast > 15.0 && rightSlow < -15.0 && leftFast < -15.0 && leftSlow > 15.0;

        std::snprintf(text, sizeof text, "(4 kHz over 250 Hz, dB: right fast %+.0f slow %+.0f; left fast %+.0f slow %+.0f)", rightFast, rightSlow, leftFast, leftSlow);
        check("10. right: high band fastest. left: low band fastest", ok, text);
    }

    // 11. Orbit moves the central band.
    {
        const long d = 24000;
        const auto low = impulseResponse(0.0, 0.5, 500.0, 2 * d);
        const auto high = impulseResponse(1.0, 0.5, 500.0, 2 * d);

        auto ratio = [&](const std::vector<float>& x)
        {
            return 10.0 * std::log10(power(x, d, 4096, 4000.0) / std::max(1.0e-30, power(x, d, 4096, 250.0)));
        };

        const double atLow = ratio(low), atHigh = ratio(high);

        std::snprintf(text, sizeof text, "(4 kHz over 250 Hz: Orbit 250 Hz %+.1f dB, Orbit 4 kHz %+.1f dB)", atLow, atHigh);
        check("11. Orbit at 250 Hz and 4 kHz tilt the central echo by over 20 dB", atHigh - atLow > 20.0, text);
    }

    // 12. Silence in gives exactly silence out, with every chain active.
    {
        ChainBank bank;
        bank.prepare(fs);
        bank.setControls(orbitHz(0.3), 1.0);
        bank.setTiming(125.0, 1, false);
        bool ok = true;

        for (long n = 0; n < 5 * 48000; ++n)
        {
            float wl, wr;
            bank.process(0.0f, 0.0f, 0.96f, wl, wr);
            ok = ok && wl == 0.0f && wr == 0.0f;
        }

        check("12. silence in, silence out with all five chains active", ok);
    }

    // 13. Stability: 60 s of full-scale noise at the feedback cap with every chain, then silence.
    {
        std::mt19937 rng(8);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        bool ok = true;
        double peak = 0.0, tail = 0.0;

        for (const double orbitKnob : { 0.0, 0.5, 1.0 })
            for (const int side : { 1, -1 })
            {
                ChainBank bank;
                bank.prepare(fs);
                bank.setControls(orbitHz(orbitKnob), 1.0);
                bank.setTiming(125.0, side, false);

                for (long n = 0; n < 60 * 48000; ++n)
                {
                    float wl, wr;
                    bank.process(softClip(noise(rng)), softClip(noise(rng)), feedbackCap, wl, wr);
                    ok = ok && std::isfinite(wl) && std::isfinite(wr);
                    peak = std::max({ peak, static_cast<double>(std::abs(wl)), static_cast<double>(std::abs(wr)) });
                }

                for (long n = 0; n < 60 * 48000; ++n)
                {
                    float wl, wr;
                    bank.process(0.0f, 0.0f, feedbackCap, wl, wr);

                    if (n > 50 * 48000)
                        tail = std::max({ tail, static_cast<double>(std::abs(wl)), static_cast<double>(std::abs(wr)) });
                }
            }

        std::snprintf(text, sizeof text, "(wet peak %.2f before the output clip, tail after 50 s %.1e)", peak, tail);
        check("13. 60 s of noise at the cap, six settings: finite, bounded, dies away", ok && peak < 8.0 && tail < 0.05, text);
    }

    // 14. Sweeping Orbit and Complexity makes no clicks.
    {
        ChainBank bank;
        bank.prepare(fs);
        bank.setControls(orbitHz(0.0), 0.0);
        bank.setTiming(125.0, 1, false);

        const double amplitude = 0.5;
        float previous = 0.0f;
        double worst = 0.0;

        for (long n = 0; n < 20 * 48000; ++n)
        {
            const double t = static_cast<double>(n) / (20.0 * 48000.0);
            bank.setControls(orbitHz(t), complexityDistance(0.5 + 0.5 * std::sin(t * 12.0)));

            const float x = static_cast<float>(amplitude * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(n) / fs));
            float wl, wr;
            bank.process(x, x, 0.3f, wl, wr);

            if (n > 48000)
                worst = std::max(worst, static_cast<double>(std::abs(wl - previous)));

            previous = wl;
        }

        // Five chains at once can add up, so the bound is the wet sum's own: a sine of amplitude 0.5 times
        // the sum of the five levels (2.6) at 1 kHz.
        const double limit = amplitude * 2.0 * kPi * 1000.0 / fs * 2.6 * 1.7;

        std::snprintf(text, sizeof text, "(largest step %.4f, limit %.4f)", worst, limit);
        check("14. 20 s sweep of Orbit and Complexity: no step above the signal's own", worst < limit, text);
    }

    // 15. A jump in Complexity arrives smoothly: the levels glide and settle.
    {
        ChainBank bank;
        bank.prepare(fs);
        bank.setControls(orbitHz(0.5), 0.0);
        bank.setTiming(250.0, 1, false);

        bank.setControls(orbitHz(0.5), 1.0);

        double previous = 0.0;
        bool rising = true;
        long settled = -1;

        for (long n = 0; n < 2 * 48000; ++n)
        {
            float wl, wr;
            bank.process(0.0f, 0.0f, 0.0f, wl, wr);

            const double level = bank.currentLevel(3);
            rising = rising && level >= previous;
            previous = level;

            if (settled < 0 && level > 0.99 * chainLevel(3, 1.0))
                settled = n;
        }

        std::snprintf(text, sizeof text, "(tertiary level reaches 99%% after %.0f ms)", static_cast<double>(settled) / fs * 1000.0);
        check("15. a jump in Complexity: levels rise without a step and settle", rising && settled > 0 && settled < 48000 / 2, text);
    }

    // 16. Presence: balanced at centre, +3 / -9 dB left, -3 / +6 dB right, straight in dB.
    {
        auto db = [](double g) { return 20.0 * std::log10(g); };

        const auto centre = presenceGains(0.5), left = presenceGains(0.0), right = presenceGains(1.0);
        const auto halfLeft = presenceGains(0.25), halfRight = presenceGains(0.75);

        const bool ok = centre.central == 1.0 && centre.added == 1.0
                     && near(db(left.central), 3.0, 1.0e-9) && near(db(left.added), -9.0, 1.0e-9)
                     && near(db(right.central), -3.0, 1.0e-9) && near(db(right.added), 6.0, 1.0e-9)
                     && near(db(halfLeft.central), 1.5, 1.0e-9) && near(db(halfLeft.added), -4.5, 1.0e-9)
                     && near(db(halfRight.central), -1.5, 1.0e-9) && near(db(halfRight.added), 3.0, 1.0e-9);

        check("16. Presence: 0 dB at centre, +3/-9 left, -3/+6 right, linear in dB", ok);
    }

    // 17. Character mapping: exactly clean at centre, ping-pong left, analogue right, no jumps.
    {
        const auto centre = characterParams(0.0), left = characterParams(-1.0), right = characterParams(1.0);

        bool ok = centre.cross == 0.0 && centre.lowPassHz == 8000.0 && centre.drive == 0.0 && centre.asymmetry == 0.0
               && left.cross == 1.0 && left.lowPassHz == 8000.0 && left.drive == 0.0
               && near(right.lowPassHz, 4500.0, 1.0e-6) && near(right.drive, 2.5) && near(right.asymmetry, 0.15) && right.cross == 0.0;

        double worst = 0.0;

        for (int k = 1; k <= 2000; ++k)
        {
            const auto a = characterParams(-1.0 + (k - 1) / 1000.0), b = characterParams(-1.0 + k / 1000.0);
            worst = std::max({ worst, std::abs(a.cross - b.cross), std::abs(a.drive - b.drive) / 2.5, std::abs(a.lowPassHz - b.lowPassHz) / 8000.0 });
        }

        std::snprintf(text, sizeof text, "(largest step %.4f per 0.001)", worst);
        check("17. Character: clean at 0 exactly; cross 1 left; 4.5 kHz, drive 2.5 right", ok && worst < 0.003, text);
    }

    // 18. Presence through the bank: with every chain on, the added chains move against the central one.
    {
        const long d = 24000;
        auto measure = [&](double presenceKnob)
        {
            ChainBank bank;
            bank.prepare(fs);
            bank.setControls(orbitHz(0.5), 1.0, presenceKnob, 0.5);
            bank.setTiming(500.0, 1, false);

            std::vector<float> out(static_cast<size_t>(5 * d));

            for (long n = 0; n < 5 * d; ++n)
            {
                float wl, wr;
                bank.process(n == 0 ? 0.5f : 0.0f, n == 0 ? 0.5f : 0.0f, 0.0f, wl, wr);
                out[static_cast<size_t>(n)] = wl;
            }

            // Tertiary high at D/4 against central at D, in dB.
            return 10.0 * std::log10(energy(out, d / 4, 6000) / energy(out, d, 6000));
        };

        const double atCentre = measure(0.5), atRight = measure(1.0), atLeft = measure(0.0);

        // Right: added +6, central -3, so +9 dB against the centre. Left: added -9, central +3, so -12 dB.
        const bool ok = std::abs((atRight - atCentre) - 9.0) < 0.6 && std::abs((atLeft - atCentre) + 12.0) < 0.6;

        std::snprintf(text, sizeof text, "(added vs central: %+.1f dB at centre, %+.1f right (%+.1f), %+.1f left (%+.1f))",
                      atCentre, atRight, atRight - atCentre, atLeft, atLeft - atCentre);
        check("18. Presence in the bank: +9 dB right and -12 dB left, added against central", ok, text);
    }

    // 19. Character left in the bank: ping-pong at the bank's output, on every chain.
    {
        ChainBank bank;
        bank.prepare(fs);
        bank.setControls(orbitHz(0.5), 0.0, 0.5, 0.0);          // Character at the left end
        bank.setTiming(125.0, 1, false);                        // 6000 samples

        const long d = 6000;
        std::vector<float> l(static_cast<size_t>(4 * d + 3000)), r(l.size());

        for (long n = 0; n < static_cast<long>(l.size()); ++n)
        {
            float wl, wr;
            bank.process(n == 0 ? 0.5f : 0.0f, n == 0 ? 0.5f : 0.0f, 0.45f, wl, wr);
            l[static_cast<size_t>(n)] = wl;
            r[static_cast<size_t>(n)] = wr;
        }

        // The other side is not exactly zero after repeat 1 (the DC blocker's slow tail rides along), so
        // "silent" means more than 20 dB below the side that is sounding.
        const long window = 3000;
        auto quiet = [](double other, double main) { return other < 0.01 * main; };

        const bool ok = energy(l, d, window) > 1.0e-6 && energy(r, d, window) == 0.0
                     && quiet(energy(l, 2 * d, window), energy(r, 2 * d, window)) && energy(r, 2 * d, window) > 1.0e-8
                     && energy(l, 3 * d, window) > 1.0e-10 && quiet(energy(r, 3 * d, window), energy(l, 3 * d, window));

        std::snprintf(text, sizeof text, "(repeat 1 L %.1e R %.1e; repeat 2 L %.1e R %.1e)", energy(l, d, window), energy(r, d, window), energy(l, 2 * d, window), energy(r, 2 * d, window));
        check("19. Character left, whole bank: repeats alternate left, right, left", ok, text);
    }

    // 20. Character right in the bank: each repeat is darker than with Character at centre.
    {
        const long d = 6000;
        auto darkness = [&](double characterKnob)
        {
            ChainBank bank;
            bank.prepare(fs);
            bank.setControls(orbitHz(0.5), 0.0, 0.5, characterKnob);
            bank.setTiming(125.0, 1, false);

            std::vector<float> out(static_cast<size_t>(4 * d));

            for (long n = 0; n < 4 * d; ++n)
            {
                float wl, wr;
                bank.process(n == 0 ? 0.3f : 0.0f, n == 0 ? 0.3f : 0.0f, 0.6f, wl, wr);
                out[static_cast<size_t>(n)] = wl;
            }

            // Share of the energy above 3 kHz in repeat 3, against repeat 1, in dB.
            auto top = [&](long at) { return power(out, at, 3000, 6000.0) / std::max(1.0e-30, energy(out, at, 3000)); };
            return 10.0 * std::log10(top(3 * d) / top(d));
        };

        const double clean = darkness(0.5), analogue = darkness(1.0);

        std::snprintf(text, sizeof text, "(top share of repeat 3 against repeat 1: %+.1f dB clean, %+.1f dB analogue)", clean, analogue);
        check("20. Character right: the repeats lose top faster than at centre", analogue < clean - 3.0, text);
    }

    // 21. Sweeping Presence and Character makes no clicks; Character comes back to exactly 0.
    {
        ChainBank bank;
        bank.prepare(fs);
        bank.setControls(orbitHz(0.5), 0.8, 0.5, 0.5);
        bank.setTiming(125.0, 1, false);

        float previous = 0.0f;
        double worst = 0.0;

        for (long n = 0; n < 20 * 48000; ++n)
        {
            const double t = static_cast<double>(n) / (20.0 * 48000.0);
            bank.setControls(orbitHz(0.5), 0.8, 0.5 + 0.5 * std::sin(t * 30.0), 0.5 + 0.5 * std::sin(t * 17.0));

            const float x = static_cast<float>(0.5 * std::sin(2.0 * kPi * 1000.0 * static_cast<double>(n) / fs));
            float wl, wr;
            bank.process(x, x, 0.45f, wl, wr);

            if (n > 48000)
                worst = std::max(worst, static_cast<double>(std::abs(wl - previous)));

            previous = wl;
        }

        // Back to centre, and rest.
        bank.setControls(orbitHz(0.5), 0.8, 0.5, 0.5);

        for (long n = 0; n < 5 * 48000; ++n)
        {
            float wl, wr;
            bank.process(0.0f, 0.0f, 0.45f, wl, wr);
        }

        // With Presence at the right end the added chains are +6 dB: the five levels add to about 4.8.
        const double limit = 0.5 * 2.0 * kPi * 1000.0 / fs * 4.8 * 1.7;

        std::snprintf(text, sizeof text, "(largest step %.4f, limit %.4f, Character position after rest %.1e)", worst, limit, bank.currentCharacter());
        check("21. 20 s sweep of Presence and Character: no clicks; Character rests at exactly 0", worst < limit && bank.currentCharacter() == 0.0, text);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
