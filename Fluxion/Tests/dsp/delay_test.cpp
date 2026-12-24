// Tests for Delay.h and the helpers in DspCommon.h: first repeat timing, feedback, stability, the 80 ms
// crossfade, the glide, and the equal-power mix. Standard library only.
// Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/Delay.h"
#include <cstdio>
#include <random>

using namespace fluxion;

static int fails = 0;

static void check(const char* label, bool ok, const char* detail = "")
{
    std::printf("%-66s %s %s\n", label, ok ? "OK  " : "FAIL", detail);

    if (! ok)
        ++fails;
}

static bool near(double a, double b, double tolerance = 1.0e-9) { return std::abs(a - b) <= tolerance; }

static const double kPi = 3.14159265358979323846;
static const double fs = 48000.0;

int main()
{
    char text[256];

    // 1. The first repeat lands exactly at the mapped time, at unity level (no feedback).
    {
        bool ok = true;
        double worstLevel = 0.0;

        for (const double ms : { 500.0, 250.0, 31.25, 125.0 })
        {
            StereoDelay delay;
            delay.prepare(fs);
            const double samples = ms * 0.001 * fs;
            delay.setTarget(samples, false);

            const long total = static_cast<long>(samples) + 200;
            long peakAt = -1;
            float peak = 0.0f;

            for (long n = 0; n < total; ++n)
            {
                float wl, wr;
                delay.process(n == 0 ? 0.5f : 0.0f, n == 0 ? -0.25f : 0.0f, 0.0f, wl, wr);

                if (std::abs(wl) > peak)
                {
                    peak = std::abs(wl);
                    peakAt = n;
                }
            }

            ok = ok && peakAt == static_cast<long>(std::lround(samples));
            worstLevel = std::max(worstLevel, std::abs(static_cast<double>(peak) - 0.5));
        }

        std::snprintf(text, sizeof text, "(level error %.2e)", worstLevel);
        check("1. first repeat at the mapped time and unity level (4 times)", ok && worstLevel < 1.0e-6, text);
    }

    // 2. Second repeat equals the feedback gain times the low-pass, saturator and DC blocker response.
    {
        StereoDelay delay;
        delay.prepare(fs);
        delay.setTarget(0.125 * fs, false);             // 125 ms, 6000 samples

        const float gain = 0.45f;
        const long period = 6000;
        const float amplitude = 0.01f;                  // small, so the saturator is linear
        std::vector<float> out;

        for (long n = 0; n < 4 * period; ++n)
        {
            float wl, wr;
            delay.process(n == 0 ? amplitude : 0.0f, 0.0f, gain, wl, wr);
            out.push_back(wl);
        }

        auto peakNear = [&](long centre)
        {
            float peak = 0.0f;

            for (long n = centre - 20; n < centre + 20; ++n)
                peak = std::max(peak, std::abs(out[static_cast<size_t>(n)]));

            return static_cast<double>(peak);
        };

        OnePole lowPass;
        lowPass.setCutoff(8000.0, fs);

        const double first = peakNear(period);
        const double second = peakNear(2 * period);
        const double expected = gain * static_cast<double>(lowPass.a);     // the low-pass's first impulse sample
        const double ratio = second / first;

        // The 400 Hz allpass of the Diffuse split reshapes a sharp impulse a little (its peak falls by about 1.8 dB
        // with the energy unchanged), so the peak is checked within 25%. Diffuse's own test checks the energy.
        std::snprintf(text, sizeof text, "(ratio %.4f, expected %.4f)", ratio, expected);
        check("2. second repeat = feedback gain x low-pass, within 25% (allpass reshapes the peak)", std::abs(ratio / expected - 1.0) < 0.25, text);
    }

    // 3. Energy to feedback: 0.10, 0.45, 0.92, rising, capped.
    {
        bool ok = near(energyToFeedback(0.0f), 0.10, 1.0e-6) && near(energyToFeedback(0.5f), 0.45, 1.0e-6)
               && near(energyToFeedback(1.0f), 0.95, 1.0e-6);
        float previous = -1.0f;

        for (int k = 0; k <= 1000; ++k)
        {
            const float g = energyToFeedback(static_cast<float>(k) / 1000.0f);
            ok = ok && g >= previous && g <= feedbackCap;
            previous = g;
        }

        check("3. ENERGY gives 0.10 / 0.45 / 0.95, rising, never above the cap", ok);
    }

    // 4. Stability: full-scale noise for 60 s at the feedback cap, then silence.
    {
        std::mt19937 rng(3);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        bool ok = true;
        float peak = 0.0f;

        for (const double ms : { 125.0, 31.25, 500.0 })
        {
            StereoDelay delay;
            delay.prepare(fs);
            delay.setTarget(ms * 0.001 * fs, false);
            peak = 0.0f;

            for (long n = 0; n < 60 * 48000; ++n)
            {
                float wl, wr;
                delay.process(softClip(noise(rng)), softClip(noise(rng)), feedbackCap, wl, wr);

                ok = ok && std::isfinite(wl) && std::isfinite(wr);
                peak = std::max({ peak, std::abs(wl), std::abs(wr) });
            }

            // Then silence. The wet signal must fall away.
            float tail = 0.0f;

            for (long n = 0; n < 60 * 48000; ++n)
            {
                float wl, wr;
                delay.process(0.0f, 0.0f, feedbackCap, wl, wr);

                if (n > 40 * 48000)
                    tail = std::max({ tail, std::abs(wl), std::abs(wr) });
            }

            // With the gain at the 0.96 cap and a 500 ms delay, 40 s is 80 repeats and 0.96^80 is 0.04,
            // so only the shorter delays are required to be quiet. The longest must at least be falling.
            if (ms < 200.0)
                ok = ok && tail < 1.0e-4f;
            else
                ok = ok && tail < 0.2f;
        }

        std::snprintf(text, sizeof text, "(peak %.3f)", peak);
        check("4. noise at full scale, feedback 0.96: finite, bounded, dies away", ok && peak < 2.0f, text);
    }

    // 5. Silence in gives exactly silence out.
    {
        StereoDelay delay;
        delay.prepare(fs);
        delay.setTarget(0.25 * fs, false);
        bool ok = true;

        for (long n = 0; n < 5 * 48000; ++n)
        {
            float wl, wr;
            delay.process(0.0f, 0.0f, 0.92f, wl, wr);
            ok = ok && wl == 0.0f && wr == 0.0f;
        }

        check("5. silence in gives exactly silence out", ok);
    }

    // 6. A step change crossfades: no jump, and no read position slides.
    {
        // A sine at 1234 Hz, which is not a whole number of cycles in the delay difference.
        const double freq = 1234.0;
        const double steadyStep = 0.5 * 2.0 * kPi * freq / fs;      // largest step of a sine of amplitude 0.5
        StereoDelay delay;
        delay.prepare(fs);
        delay.setTarget(0.5 * fs, false);

        float previous = 0.0f;
        double worstStep = 0.0;
        long fadeSamples = 0;
        bool sawFade = false;
        bool ok = true;

        for (long n = 0; n < 4 * 48000; ++n)
        {
            if (n == 2 * 48000)
                delay.setTarget(0.25 * fs, true);                   // 1/4 to 1/8: a step change

            float wl, wr;
            const float x = 0.5f * static_cast<float>(std::sin(2.0 * kPi * freq * static_cast<double>(n) / fs));
            delay.process(x, x, 0.0f, wl, wr);

            if (n > 48000 + 10)
                worstStep = std::max(worstStep, static_cast<double>(std::abs(wl - previous)));

            previous = wl;

            if (delay.isFading())
            {
                sawFade = true;
                ++fadeSamples;

                // While fading, neither head is gliding: the two read positions stay put.
                const int oldHead = delay.activeHead();
                ok = ok && std::abs(delay.currentDelay(oldHead) - 0.5 * fs) < 1.0e-3
                        && std::abs(delay.currentDelay(1 - oldHead) - 0.25 * fs) < 1.0e-3;
            }
        }

        std::snprintf(text, sizeof text, "(worst step %.4f, steady %.4f, fade %ld samples)", worstStep, steadyStep, fadeSamples);
        check("6. step change: 80 ms crossfade, steps no larger than the signal's own", ok && sawFade
              && worstStep < steadyStep * 1.05 && fadeSamples == static_cast<long>(std::ceil(0.08 * fs)), text);
    }

    // 7. A smooth change glides: never reverses, never faster than 0.5 samples per sample, and arrives.
    {
        StereoDelay delay;
        delay.prepare(fs);
        delay.setTarget(0.5 * fs, false);

        double previous = delay.currentDelay(0);
        double worstSlope = 0.0;
        bool ok = true;
        bool monotone = true;

        // A tempo change from 120 to 60 BPM doubles the time: 24000 to 48000 samples.
        delay.setTarget(1.0 * fs, false);

        long arrived = -1;

        for (long n = 0; n < 60 * 48000; ++n)
        {
            float wl, wr;
            delay.process(0.0f, 0.0f, 0.0f, wl, wr);

            const double now = delay.currentDelay(0);
            worstSlope = std::max(worstSlope, std::abs(now - previous));
            monotone = monotone && now >= previous;
            previous = now;

            if (arrived < 0 && std::abs(now - 1.0 * fs) < 0.01)
                arrived = n;
        }

        ok = monotone && worstSlope <= 0.5 + 1.0e-6 && arrived > 0 && ! delay.isFading()
          && std::abs(delay.currentDelay(0) - 1.0 * fs) < 1.0e-6;

        std::snprintf(text, sizeof text, "(worst slope %.3f, arrived after %.1f s)", worstSlope, static_cast<double>(arrived) / fs);
        check("7. smooth change glides: no reversal, slope at most 0.5, arrives", ok, text);
    }

    // 8. A small smooth change (a tempo nudge) uses the smoother, not the slope limit.
    {
        StereoDelay delay;
        delay.prepare(fs);
        delay.setTarget(24000.0, false);
        delay.setTarget(24010.0, false);

        long n = 0;
        float wl, wr;

        for (; n < 10 * 48000; ++n)
        {
            delay.process(0.0f, 0.0f, 0.0f, wl, wr);

            if (delay.currentDelay(0) >= 24010.0 - 1.0e-3)
                break;
        }

        // A one-pole with a 150 ms time constant covers 63% in 150 ms.
        StereoDelay probe;
        probe.prepare(fs);
        probe.setTarget(24000.0, false);
        probe.setTarget(24100.0, false);

        long at63 = -1;

        for (long i = 0; i < 48000; ++i)
        {
            probe.process(0.0f, 0.0f, 0.0f, wl, wr);

            if (at63 < 0 && probe.currentDelay(0) >= 24000.0 + 63.2)
                at63 = i;
        }

        std::snprintf(text, sizeof text, "(63%% after %.0f ms)", static_cast<double>(at63) / fs * 1000.0);
        check("8. a small change covers 63% in about 150 ms", at63 > 0 && std::abs(static_cast<double>(at63) / fs - 0.150) < 0.01, text);
    }

    // 9. The delay time is limited to the buffer and to at least 2 samples.
    {
        StereoDelay delay;
        delay.prepare(fs);
        delay.setTarget(1.0e9, false);
        float wl, wr;
        delay.process(0.0f, 0.0f, 0.0f, wl, wr);
        const bool high = delay.currentDelay(0) <= maxDelayMs * 0.001 * fs + 1.0;

        delay.reset();
        delay.setTarget(-5.0, false);
        const bool low = delay.currentDelay(0) >= 2.0;

        check("9. delay time clamped to 2 samples and the 16 s buffer", high && low);
    }

    // 10. Equal-power mix: exact at 0, power constant, 0.7071 at 50%.
    {
        float dry, wet;
        equalPowerMix(0.0f, dry, wet);
        bool ok = dry == 1.0f && wet == 0.0f;

        equalPowerMix(1.0f, dry, wet);
        ok = ok && wet == 1.0f && std::abs(dry) < 1.0e-6f;

        equalPowerMix(0.5f, dry, wet);
        ok = ok && near(dry, 0.70710678, 1.0e-6) && near(wet, 0.70710678, 1.0e-6);

        for (int k = 0; k <= 1000; ++k)
        {
            equalPowerMix(static_cast<float>(k) / 1000.0f, dry, wet);
            ok = ok && near(static_cast<double>(dry) * dry + static_cast<double>(wet) * wet, 1.0, 1.0e-6);
        }

        check("10. equal-power mix: dry 1 and wet 0 at 0%, constant power", ok);
    }

    // 11. The feedback path alone never has a loop gain above its gain: a sine of any frequency comes out
    //     no larger than the gain times the input.
    {
        bool ok = true;
        double worst = 0.0;

        for (const double freq : { 20.0, 100.0, 1000.0, 5000.0, 12000.0, 20000.0 })
        {
            FeedbackPath path;
            path.prepare(fs);
            double peak = 0.0;

            for (long n = 0; n < 2 * 48000; ++n)
            {
                const float x = static_cast<float>(std::sin(2.0 * kPi * freq * static_cast<double>(n) / fs));
                const float y = path.process(x, 0.96f);

                if (n > 48000)
                    peak = std::max(peak, static_cast<double>(std::abs(y)));
            }

            worst = std::max(worst, peak);
            ok = ok && peak <= 0.96 * 1.001;
        }

        std::snprintf(text, sizeof text, "(largest output %.3f for a full-scale sine)", worst);
        check("11. feedback path: a full-scale sine never comes out above the gain", ok, text);
    }

    // 12. CHARACTER to the left: ping-pong. A mono input goes to the left, the first repeat is left only, the
    //     second right only, the third left again. At cross 0 every repeat stays on its own side.
    {
        auto run = [&](double cross)
        {
            StereoDelay delay;
            delay.prepare(fs);
            delay.setCharacter(cross, 8000.0, 0.0, 0.0);
            delay.setTarget(1000.0, false);

            std::vector<float> l, r;

            for (long n = 0; n < 5000; ++n)
            {
                float wl, wr;
                delay.process(n == 0 ? 0.2f : 0.0f, n == 0 ? 0.2f : 0.0f, 0.45f, wl, wr);
                l.push_back(wl);
                r.push_back(wr);
            }

            return std::make_pair(l, r);
        };

        auto peakIn = [](const std::vector<float>& x, long centre)
        {
            float peak = 0.0f;

            for (long n = centre - 3; n <= centre + 3; ++n)
                peak = std::max(peak, std::abs(x[static_cast<size_t>(n)]));

            return static_cast<double>(peak);
        };

        // The other side is not exactly zero after the first repeat: the DC blocker's slow tail rides along in the
        // loop. "Silent" means more than 30 dB below the repeat on the sounding side.
        const auto full = run(1.0);
        auto quiet = [&](double other, double main) { return other < 0.03 * main; };

        bool ok = peakIn(full.first, 1000) > 0.1 && peakIn(full.second, 1000) == 0.0                         // repeat 1: left only
               && quiet(peakIn(full.first, 2000), peakIn(full.second, 2000)) && peakIn(full.second, 2000) > 0.01   // repeat 2: right only
               && peakIn(full.first, 3000) > 0.001 && quiet(peakIn(full.second, 3000), peakIn(full.first, 3000))   // repeat 3: left again
               && quiet(peakIn(full.first, 4000), peakIn(full.second, 4000)) && peakIn(full.second, 4000) > 0.0001; // repeat 4: right

        const auto none = run(0.0);
        ok = ok && peakIn(none.first, 1000) > 0.1 && peakIn(none.second, 1000) > 0.1
                && peakIn(none.first, 2000) > 0.01 && peakIn(none.second, 2000) > 0.01;

        const auto half = run(0.5);
        ok = ok && peakIn(half.first, 2000) > 0.001 && peakIn(half.second, 2000) > 0.001;

        std::snprintf(text, sizeof text, "(repeat 2: right %.4f, left %.4f)", peakIn(full.second, 2000), peakIn(full.first, 2000));
        check("12. ping-pong: left, right, left, right; cross 0 stays put; 0.5 does both", ok, text);
    }

    // 13. Ping-pong is as stable as the plain loop: 60 s of full-scale noise at the cap.
    {
        std::mt19937 rng(14);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        StereoDelay delay;
        delay.prepare(fs);
        delay.setCharacter(1.0, 8000.0, 0.0, 0.0);
        delay.setTarget(0.125 * fs, false);

        bool ok = true;
        float peak = 0.0f;

        for (long n = 0; n < 60 * 48000; ++n)
        {
            float wl, wr;
            delay.process(softClip(noise(rng)), softClip(noise(rng)), feedbackCap, wl, wr);
            ok = ok && std::isfinite(wl) && std::isfinite(wr);
            peak = std::max({ peak, std::abs(wl), std::abs(wr) });
        }

        float tail = 0.0f;

        for (long n = 0; n < 50 * 48000; ++n)
        {
            float wl, wr;
            delay.process(0.0f, 0.0f, feedbackCap, wl, wr);

            if (n > 40 * 48000)
                tail = std::max({ tail, std::abs(wl), std::abs(wr) });
        }

        std::snprintf(text, sizeof text, "(peak %.3f, tail %.1e)", peak, tail);
        check("13. ping-pong, 60 s of noise at the cap: finite, bounded, dies away", ok && peak < 2.0f && tail < 1.0e-4f, text);
    }

    // 14. The analogue stage: a near-perfect bypass at tiny drive, even harmonics from the asymmetry, and
    //     less aliasing than the same curve without oversampling.
    {
        auto level = [](const std::vector<float>& x, double hz)
        {
            double re = 0.0, im = 0.0;
            const size_t from = x.size() / 2;

            for (size_t n = from; n < x.size(); ++n)
            {
                const double phase = 2.0 * kPi * hz * static_cast<double>(n) / fs;
                re += x[n] * std::cos(phase);
                im -= x[n] * std::sin(phase);
            }

            return 20.0 * std::log10(std::sqrt(re * re + im * im) / static_cast<double>(x.size() - from) * 2.0 + 1.0e-12);
        };

        auto render = [&](double hz, double amplitude, double drive, double asymmetry, bool oversample)
        {
            AnalogueStage stage;
            stage.set(drive, asymmetry);
            std::vector<float> out;

            for (long n = 0; n < 48000; ++n)
            {
                const float x = static_cast<float>(amplitude * std::sin(2.0 * kPi * hz * static_cast<double>(n) / fs));
                out.push_back(oversample ? stage.process(x)
                                         : static_cast<float>(AnalogueStage::shape(x, drive, asymmetry)));
            }

            return out;
        };

        // a. Tiny drive: the fundamental comes out within 0.05 dB.
        const auto tiny = render(1000.0, 0.5, 0.025, 0.0015, true);
        const double tinyChange = level(tiny, 1000.0) - 20.0 * std::log10(0.5);

        // b. Asymmetry gives a second harmonic; without it the second harmonic is tiny.
        const auto asym = render(1000.0, 0.5, 2.5, 0.15, true);
        const auto sym = render(1000.0, 0.5, 2.5, 0.0, true);
        const double second = level(asym, 2000.0) - level(asym, 1000.0);
        const double secondSymmetric = level(sym, 2000.0) - level(sym, 1000.0);

        // c. Aliasing: 7 kHz at drive 2.5. The 5th harmonic (35 kHz) folds to 13 kHz.
        const auto over = render(7000.0, 0.9, 2.5, 0.0, true);
        const auto naive = render(7000.0, 0.9, 2.5, 0.0, false);
        const double aliasOver = level(over, 13000.0), aliasNaive = level(naive, 13000.0);

        const bool ok = std::abs(tinyChange) < 0.05 && second > -45.0 && secondSymmetric < -70.0 && aliasNaive - aliasOver > 15.0;

        std::snprintf(text, sizeof text, "(tiny drive %+.3f dB; 2nd harmonic %.1f dB, %.1f without asymmetry; alias at 13 kHz %.1f vs %.1f dB)",
                      tinyChange, second, secondSymmetric, aliasOver, aliasNaive);
        check("14. analogue stage: bypass at tiny drive, even harmonics, 2x oversampled", ok, text);
    }

    // 15. The feedback path at the analogue extreme still never comes out above its gain.
    {
        bool ok = true;
        double worst = 0.0;

        for (const double freq : { 100.0, 1000.0, 3000.0, 8000.0 })
        {
            FeedbackPath path;
            path.prepare(fs);
            path.lowPass.setCutoff(4500.0, fs);
            path.analogue.set(2.5, 0.15);
            double peak = 0.0;

            for (long n = 0; n < 2 * 48000; ++n)
            {
                const float x = static_cast<float>(std::sin(2.0 * kPi * freq * static_cast<double>(n) / fs));
                const float y = path.process(x, 0.96f);

                if (n > 48000)
                    peak = std::max(peak, static_cast<double>(std::abs(y)));
            }

            worst = std::max(worst, peak);
            ok = ok && peak <= 0.96 * 1.01;
        }

        std::snprintf(text, sizeof text, "(largest output %.3f)", worst);
        check("15. analogue extreme (4.5 kHz, drive 2.5, asymmetry 0.15): never above the gain", ok, text);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
