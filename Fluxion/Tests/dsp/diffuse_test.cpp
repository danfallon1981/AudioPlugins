// Tests for Diffuse.h and DIFFUSE inside the delay. Standard library only.
// Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/Delay.h"
#include <cstdio>
#include <random>

using namespace fluxion;

static int fails = 0;

static void check(const char* label, bool ok, const char* detail = "")
{
    std::printf("%-74s %s %s\n", label, ok ? "OK  " : "FAIL", detail);

    if (! ok)
        ++fails;
}

static const double kPi = 3.14159265358979323846;
static const double fs = 48000.0;

// Steady gain of the stage at one frequency, in dB, for a knob position.
static double stageGainDb(double position, double hz)
{
    DiffuseStage stage;
    stage.prepare(fs);
    stage.set(position);
    double sum = 0.0;
    long count = 0;

    // RMS, not the largest sample: near 18 kHz the samples miss the crest of the sine.
    for (long n = 0; n < 3 * 48000; ++n)
    {
        const float x = static_cast<float>(std::sin(2.0 * kPi * hz * static_cast<double>(n) / fs));
        const float y = stage.process(x);

        if (n > 2 * 48000)
        {
            sum += static_cast<double>(y) * y;
            ++count;
        }
    }

    return 20.0 * std::log10(std::max(std::sqrt(2.0 * sum / static_cast<double>(count)), 1.0e-12));
}

int main()
{
    char text[320];

    // 1. Allpass: a plain delay at gain 0, unit energy at 0.6.
    {
        Allpass ap;
        ap.prepare(139);
        std::vector<float> out;

        for (long n = 0; n < 300; ++n)
            out.push_back(ap.process(n == 0 ? 1.0f : 0.0f, 0.0f));

        bool delay = true;

        for (long n = 0; n < 300; ++n)
            delay = delay && out[static_cast<size_t>(n)] == (n == 139 ? 1.0f : 0.0f);

        ap.reset();
        double energy = 0.0;

        for (long n = 0; n < 40000; ++n)
        {
            const float y = ap.process(n == 0 ? 1.0f : 0.0f, 0.6f);
            energy += static_cast<double>(y) * y;
        }

        std::snprintf(text, sizeof text, "(energy at gain 0.6: %.5f)", energy);
        check("1. allpass: a plain delay at gain 0, energy 1.0 at gain 0.6", delay && std::abs(energy - 1.0) < 1.0e-4, text);
    }

    // 2. The two LR4 bands add up in phase to size 1: no frequency has a gain above 1. At 12 o'clock the stage is flat.
    {
        bool ok = true;
        double worst = -100.0, lowest = 100.0;

        for (const double hz : { 30.0, 80.0, 200.0, 300.0, 400.0, 500.0, 800.0, 2000.0, 6000.0, 12000.0, 18000.0 })
        {
            const double g = stageGainDb(0.0, hz);
            worst = std::max(worst, g);
            lowest = std::min(lowest, g);
            ok = ok && std::abs(g) < 0.05;
        }

        std::snprintf(text, sizeof text, "(gain over 11 frequencies from 30 Hz to 18 kHz: %.3f to %.3f dB)", lowest, worst);
        check("2. at 12 o'clock the stage is flat: 0 dB at every frequency", ok, text);
    }

    // 3. The loop-gain guarantee: at every setting the gain stays at or below 1 at every frequency.
    {
        bool ok = true;
        double worst = -100.0;

        for (const double position : { -1.0, -0.6, -0.2, 0.2, 0.6, 1.0 })
            for (const double hz : { 30.0, 100.0, 250.0, 400.0, 600.0, 1000.0, 3000.0, 8000.0, 15000.0 })
            {
                const double g = stageGainDb(position, hz);
                worst = std::max(worst, g);
                ok = ok && g <= 0.02;
            }

        std::snprintf(text, sizeof text, "(highest gain over 54 settings and frequencies: %+.3f dB)", worst);
        check("3. at every setting and frequency the gain is at most 0 dB (loop stays safe)", ok, text);
    }

    // 4. Left end: the high band is 1.5 dB down, the low band is spread. Right end: the high band is low-passed,
    //    the low band is untouched.
    {
        const double highLeft = stageGainDb(-1.0, 4000.0), lowLeft = stageGainDb(-1.0, 100.0);
        const double highRight = stageGainDb(1.0, 8000.0), lowRight = stageGainDb(1.0, 100.0);

        // 8 kHz through a one-pole at 2.5 kHz: about -11 dB.
        const bool ok = std::abs(highLeft + 2.0) < 0.1 && std::abs(lowLeft) < 0.1
                     && highRight < -8.0 && highRight > -13.0 && std::abs(lowRight) < 0.1;

        std::snprintf(text, sizeof text, "(left: 4 kHz %+.2f, 100 Hz %+.2f; right: 8 kHz %+.2f, 100 Hz %+.2f dB)", highLeft, lowLeft, highRight, lowRight);
        check("4. left: highs -2 dB, lows level. right: highs low-passed, lows level", ok, text);
    }

    // 5. Spreading: the band that is turned on is spread out in time, the other is not. A short windowed burst
    //    in each band, and the width of the output's energy in time.
    {
        auto width = [&](double position, double hz, double cycles)
        {
            DiffuseStage stage;
            stage.prepare(fs);
            stage.set(position);

            const long burstLength = static_cast<long>(cycles / hz * fs);
            std::vector<double> energy;

            for (long n = 0; n < burstLength + 9600; ++n)
            {
                double x = 0.0;

                if (n < burstLength)
                {
                    const double window = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(n) / static_cast<double>(burstLength));
                    x = window * std::sin(2.0 * kPi * hz * static_cast<double>(n) / fs);
                }

                const double y = stage.process(static_cast<float>(x));
                energy.push_back(y * y);
            }

            double total = 0.0, mean = 0.0;

            for (size_t n = 0; n < energy.size(); ++n)
            {
                total += energy[n];
                mean += energy[n] * static_cast<double>(n);
            }

            mean /= total;
            double variance = 0.0;

            for (size_t n = 0; n < energy.size(); ++n)
                variance += energy[n] * (static_cast<double>(n) - mean) * (static_cast<double>(n) - mean);

            return std::sqrt(variance / total) / fs * 1000.0;          // milliseconds
        };

        const double lowC = width(0.0, 200.0, 2.0), lowL = width(-1.0, 200.0, 2.0), lowR = width(1.0, 200.0, 2.0);
        const double highC = width(0.0, 3000.0, 6.0), highR = width(1.0, 3000.0, 6.0), highL = width(-1.0, 3000.0, 6.0);

        // The spread band is several times wider. The other band moves by less than half a millisecond.
        const bool ok = lowL > 3.0 * lowC && std::abs(lowR - lowC) < 0.5
                     && highR > 3.0 * highC && std::abs(highL - highC) < 0.05;

        std::snprintf(text, sizeof text, "(width in ms, 200 Hz: %.2f centre, %.2f left, %.2f right; 3 kHz: %.2f centre, %.2f right, %.2f left)", lowC, lowL, lowR, highC, highR, highL);
        check("5. left spreads the lows, right spreads the highs, the other band is unchanged", ok, text);
    }

    // 6. Timing: in the delay, the repeats stay on the Grid at every setting. The energy centre of the third repeat
    //    sits at three times the delay, within 1.5 ms.
    {
        const long d = 24000;                                   // 500 ms: room for a diffused repeat to spread
        bool ok = true;
        double worstMs = 0.0;
        std::string log;

        for (const double position : { -1.0, -0.5, 0.0, 0.5, 1.0 })
        {
            StereoDelay delay;
            delay.prepare(fs);
            delay.setTarget(static_cast<double>(d), false);
            delay.setDiffuse(position);
            delay.setCharacter(0.0, 8000.0, 0.0, 0.0);

            // A burst of noise, so that centroids are meaningful.
            std::mt19937 rng(4);
            std::uniform_real_distribution<float> noise(-0.2f, 0.2f);
            std::vector<float> out;

            for (long n = 0; n < 4 * d + 10000; ++n)
            {
                float wl, wr;
                delay.process(n < 200 ? noise(rng) : 0.0f, 0.0f, 0.6f, wl, wr);
                out.push_back(wl);
            }

            auto centroid = [&](long repeat)
            {
                double total = 0.0, weighted = 0.0;

                for (long n = repeat * d - 9000; n < repeat * d + 9000; ++n)
                {
                    const double e = static_cast<double>(out[static_cast<size_t>(n)]) * out[static_cast<size_t>(n)];
                    total += e;
                    weighted += e * static_cast<double>(n);
                }

                return weighted / total - static_cast<double>(repeat * d);
            };

            const double c1 = centroid(1), c3 = centroid(3);
            const double shiftMs = (c3 - c1) / fs * 1000.0;
            worstMs = std::max(worstMs, std::abs(shiftMs));
            ok = ok && std::abs(shiftMs) < 1.5;
            log += std::to_string(shiftMs).substr(0, 5) + " ";
        }

        std::snprintf(text, sizeof text, "(third repeat centre against the first, ms, at -1, -0.5, 0, 0.5, 1: %s)", log.c_str());
        check("6. repeats stay on the Grid: the third repeat's centre within 1.5 ms of where it should be", ok, text);
    }

    // 7. Each repeat is more diffuse than the last, and the first echo is not touched.
    {
        auto peaks = [&](double position, double& first, double& third)
        {
            StereoDelay delay;
            delay.prepare(fs);
            delay.setTarget(6000.0, false);
            delay.setDiffuse(position);

            std::vector<float> out;

            for (long n = 0; n < 4 * 6000 + 100; ++n)
            {
                float wl, wr;
                delay.process(n == 0 ? 0.3f : 0.0f, 0.0f, 0.8f, wl, wr);
                out.push_back(wl);
            }

            auto peak = [&](long repeat)
            {
                float p = 0.0f;

                for (long n = repeat * 6000 - 1500; n < repeat * 6000 + 1500; ++n)
                    p = std::max(p, std::abs(out[static_cast<size_t>(n)]));

                return static_cast<double>(p);
            };

            first = peak(1);
            third = peak(3);
        };

        double f0, t0, fr, tr, fl, tl;
        peaks(0.0, f0, t0);
        peaks(1.0, fr, tr);
        peaks(-1.0, fl, tl);

        const bool ok = std::abs(fr / f0 - 1.0) < 1.0e-6 && std::abs(fl / f0 - 1.0) < 1.0e-6 && tr < 0.8 * t0 && tl < 0.95 * t0;

        std::snprintf(text, sizeof text, "(first echo %.4f, %.4f, %.4f; third repeat peak %.4f centre, %.4f right, %.4f left)", f0, fr, fl, t0, tr, tl);
        check("7. the first echo is untouched; later repeats are softer than at centre", ok, text);
    }

    // 8. Stability: 60 s of full-scale noise at the cap, both ends of Diffuse, with ping-pong and the analogue stage.
    {
        std::mt19937 rng(12);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        bool ok = true;
        double peak = 0.0, tail = 0.0;

        for (const double position : { -1.0, 1.0 })
            for (const int mode : { 0, 1, 2 })
            {
                StereoDelay delay;
                delay.prepare(fs);
                delay.setTarget(0.125 * fs, false);
                delay.setDiffuse(position);
                delay.setCharacter(mode == 1 ? 1.0 : 0.0, mode == 2 ? 4500.0 : 8000.0, mode == 2 ? 2.5 : 0.0, mode == 2 ? 0.15 : 0.0);

                for (long n = 0; n < 60 * 48000; ++n)
                {
                    float wl, wr;
                    delay.process(softClip(noise(rng)), softClip(noise(rng)), feedbackCap, wl, wr);
                    ok = ok && std::isfinite(wl) && std::isfinite(wr);
                    peak = std::max({ peak, static_cast<double>(std::abs(wl)), static_cast<double>(std::abs(wr)) });
                }

                for (long n = 0; n < 60 * 48000; ++n)
                {
                    float wl, wr;
                    delay.process(0.0f, 0.0f, feedbackCap, wl, wr);

                    if (n > 50 * 48000)
                        tail = std::max({ tail, static_cast<double>(std::abs(wl)), static_cast<double>(std::abs(wr)) });
                }
            }

        std::snprintf(text, sizeof text, "(peak %.3f, tail after 50 s %.1e)", peak, tail);
        check("8. noise at the cap, six settings of Diffuse and Character: finite, bounded, dies away", ok && peak < 2.0 && tail < 1.0e-3, text);
    }

    // 9. Silence in, silence out.
    {
        StereoDelay delay;
        delay.prepare(fs);
        delay.setTarget(0.25 * fs, false);
        delay.setDiffuse(1.0);
        bool ok = true;

        for (long n = 0; n < 5 * 48000; ++n)
        {
            float wl, wr;
            delay.process(0.0f, 0.0f, 0.95f, wl, wr);
            ok = ok && wl == 0.0f && wr == 0.0f;
        }

        check("9. silence in, silence out", ok);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
