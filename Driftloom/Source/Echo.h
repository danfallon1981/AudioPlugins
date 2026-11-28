#pragma once

// ECHO: the reflections of the recording.
//
// A tape-style delay. The reflections travel through the same imperfect
// recording environment as the original: the delay time follows the movement
// of Wander's transport, and the feedback loop darkens and softens each pass.
//
//   7 o'clock   short, intimate. Two or three close reflections that thicken
//               the sound and add proximity, rather than a clear repeat.
//   12 o'clock  one soft reflection that adds a little depth and cohesion
//               without sounding like a delay.
//   5 o'clock   long and distinct. Repeats have room to develop. Each pass
//               loses top, bends in pitch a little and is saturated a little.
//
// Time follows the knob continuously. It is smoothed and slope-limited, so
// turning the knob slides the pitch of the repeats like a real tape machine
// and never clicks.
//
// This file uses only the C++ standard library.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "DspCommon.h"
#include "OrganicMod.h"
#include "Pace.h"
#include "Travel.h"

namespace driftloom
{
    constexpr double echoShortestSeconds = 0.006;      // 7 o'clock
    constexpr double echoCentreSeconds = 0.045;        // 12 o'clock
    constexpr double echoLongestSeconds = 0.700;       // 5 o'clock
    constexpr int echoControlInterval = 32;
    constexpr double echoKnobSmoothSeconds = 0.05;
    constexpr double echoGlideSeconds = 0.15;          // time constant of the slide
    constexpr double echoMaxSlope = 0.5;               // seconds of delay change per second
    constexpr double echoStretchGlideSeconds = 1.0;    // how fast the repeat spacing may change
    constexpr double echoDcBlockHz = 15.0;
    constexpr double echoLoopDrive = 1.5;              // loop saturation, unity gain for small signals
    constexpr double echoExtraTapA = 1.9;              // thickening taps at 7 o'clock, times the delay
    constexpr double echoExtraTapB = 3.1;
    constexpr double echoBleedSeconds = 0.55;          // the faint ghost near 7 o'clock
    constexpr double echoBleedHz = 1600.0;             // dark
    constexpr float echoBleedDiffusion = 0.6f;         // smear: two allpass stages per channel

    //==========================================================================
    // Knob position p, -1 (7 o'clock) to +1 (5 o'clock), 0 at 12 o'clock.
    struct EchoSettings
    {
        double timeSeconds;      // delay of the first reflection
        double wetDb;            // level of the reflections
        double feedback;         // share of each reflection fed back
        double loopHz;           // low-pass in the feedback path, each pass
        double wanderAmount;     // how much of Wander's movement the repeats pick up
        double thickness;        // level of the two extra close taps, 0 to 1
        double bleed;            // level of the faint dark ghost, linear
    };

    inline EchoSettings echoMapping(double p) noexcept
    {
        p = std::max(-1.0, std::min(1.0, p));

        const double u = effectTravel(std::abs(p));   // 0 to 1.25, see Travel.h

        EchoSettings s;

        // Short times keep shrinking geometrically. Long times continue in a straight line,
        // so the headroom reaches about 0.86 s, not 1.4 s.
        s.timeSeconds = p < 0.0 ? echoCentreSeconds * std::pow(echoShortestSeconds / echoCentreSeconds, u)
                              : travelSize(echoCentreSeconds, echoLongestSeconds, u);

        const auto lerp = [u](double a, double b) { return a + (b - a) * u; };

        if (p < 0.0)
        {
            s.wetDb = lerp(-22.0, -10.0);
            s.feedback = lerp(0.12, 0.15);
            s.loopHz = 8000.0 * std::pow(12000.0 / 8000.0, u);
            s.wanderAmount = lerp(0.3, 0.2);
            s.thickness = u;
            s.bleed = 0.0316 * u * u;      // -30 dB at 7 o'clock, nothing at 12 o'clock
        }
        else
        {
            s.wetDb = std::min(-3.0, lerp(-22.0, -6.0));         // the headroom stops at -3 dB
            s.feedback = std::min(0.90, lerp(0.12, 0.82));         // and at 0.90, so the loop always dies away
            s.loopHz = 8000.0 * std::pow(3000.0 / 8000.0, u);
            s.wanderAmount = lerp(0.3, 0.6);
            s.thickness = 0.0;
            s.bleed = 0.0;
        }

        return s;
    }

    //==========================================================================
    // Schroeder allpass: smears a sound in time without changing its level.
    struct BleedAllpass
    {
        DelayLine line;
        int samples = 256;

        void prepare(int length)
        {
            samples = length;
            line.prepare(length + 8);
        }

        float process(float x) noexcept
        {
            const float delayed = line.read(static_cast<float>(samples));
            const float w = x - echoBleedDiffusion * delayed;
            line.write(w);
            return delayed + echoBleedDiffusion * w;
        }

        void clear() { line.clear(); }
    };

    //==========================================================================
    class EchoEngine
    {
    public:
        void prepare(double sampleRate, std::uint64_t seed = 1)
        {
            fs = sampleRate;
            knobCoef = 1.0 - std::exp(-static_cast<double>(echoControlInterval) / (echoKnobSmoothSeconds * sampleRate));
            glideCoef = 1.0 - std::exp(-1.0 / (echoGlideSeconds * sampleRate));
            maxStep = echoMaxSlope / sampleRate;
            stretchCoef = 1.0 - std::exp(-1.0 / (echoStretchGlideSeconds * sampleRate));
            looseCoef = 1.0 - std::exp(-1.0 / (0.05 * sampleRate));
            dcCoef = 1.0 - 6.283185307179586 * echoDcBlockHz / sampleRate;

            // Two seconds of delay: the longest time, the extra taps, and the movement.
            for (auto& line : lines)
                line.prepare(static_cast<int>(2.0 * sampleRate));

            // The ghost: a dark, smeared copy a little over half a second later.
            // Different smearing on each side gives it some width.
            const double ms[2][2] = { { 5.1, 8.3 }, { 6.3, 9.7 } };

            for (size_t c = 0; c < 2; ++c)
                for (size_t k = 0; k < 2; ++k)
                    bleedAllpass[c][k].prepare(static_cast<int>(std::lround(ms[c][k] * 0.001 * sampleRate)));

            bleedSamples = static_cast<float>(echoBleedSeconds * sampleRate);
            bleedCoef = 1.0 - std::exp(-6.283185307179586 * echoBleedHz / sampleRate);

            int size = 1;

            while (size < static_cast<int>(sampleRate * 1.0))
                size <<= 1;

            history.assign(static_cast<size_t>(size), 0.0f);
            historyMask = size - 1;

            restart(seed);
        }

        void reset(std::uint64_t seed = 1) { restart(seed); }

        void setKnob(double p) noexcept { targetKnob = std::max(-1.0, std::min(1.0, p)); }

        // Pace knob position, -1 to +1. See Pace.h: it stretches or shortens the spacing of
        // the repeats, never the first reflection.
        void setPaceKnob(double p) noexcept { targetPace = std::max(-1.0, std::min(1.0, p)); }

        // Change in repeat spacing per repeat right now, +0.02 is longer.
        double currentStretch() const noexcept { return stretch; }

        // Influences. Each runs -1.5 to +1.5 and does exactly nothing at 0.
        //
        // The matrix gives Echo three. Stereo flutter on the return, borrowed
        // by Tremor from Echo: independent slow gain movement on each side, about 1 dB RMS at 1.
        // Positive follows a long Echo (slow, 0.8 Hz), negative a short one (quick, 5 Hz).
        void setFlutterInfluence(double n) noexcept { flutterTarget = std::max(-1.5, std::min(1.5, n)); }

        // Jitter and a left/right offset in the delay, borrowed by Echo from Tremor, so that short taps
        // do not make a static comb: 0.1 ms between the sides and 0.015 ms RMS of jitter at 1.
        // Positive is quick (4 Hz), negative slow (0.6 Hz).
        void setJitterInfluence(double n) noexcept { jitterTarget = std::max(-1.5, std::min(1.5, n)); }

        // Looseness in the repeat spacing, borrowed from Pace (Echo turned positive). The spacing of the
        // repeats wanders by a small, smooth, random amount on top of Pace's own drag or rush. Positive n
        // (Pace forward) is quicker and smaller: 0.3 Hz corner, 0.22% RMS of the spacing at 1. Negative n
        // (Pace laid back) is slower and broader: 0.08 Hz corner, 0.6% RMS. It never touches the first
        // reflection, only the later ones. n runs -1.5 to +1.5 and does exactly nothing at 0.
        void setLoosenessInfluence(double n) noexcept { looseTarget = std::max(-1.5, std::min(1.5, n)); }

        // Test window: the change in repeat spacing this influence is making right now (0.01 is 1%).
        double loosenessNow() const noexcept { return looseNow; }

        // Test windows: the gain on each side, and the delay offset on each side in seconds.
        double flutterGainNow(int channel) const noexcept { return static_cast<double>(flutterGain[static_cast<size_t>(channel)]); }
        double jitterSecondsNow(int channel) const noexcept { return static_cast<double>(jitterNow[static_cast<size_t>(channel)]) / fs; }

        // The delay of the first reflection right now, in seconds.
        double currentTimeSeconds() const noexcept { return time; }

        // wanderOffsetSeconds is Wander's delay offset at this sample (positive means more delay).
        void processStereo(float& left, float& right, double wanderOffsetSeconds) noexcept
        {
            if (counter == 0)
            {
                controlStep();
                counter = echoControlInterval;
            }

            --counter;

            // The repeat spacing glides every sample, so the feedback delay never steps.
            stretch += stretchCoef * (stretchTarget - stretch);
            looseNow += looseCoef * (looseGoal - looseNow);

            // The delay slides towards its target, with a limit on how fast it can move.
            {
                const double step = (targetTime - time) * glideCoef;
                time += std::max(-maxStep, std::min(maxStep, step));
            }

            // Record Wander's offset. The delay deviation is how far the transport
            // has moved over the time one reflection takes to travel.
            history[static_cast<size_t>(historyWrite)] = static_cast<float>(wanderOffsetSeconds);
            historyWrite = (historyWrite + 1) & historyMask;

            const int back = std::min(historyMask, static_cast<int>(std::lround(time * fs)));
            const double past = static_cast<double>(history[static_cast<size_t>((historyWrite - 1 - back) & historyMask)]);

            const double deviation = settings.wanderAmount * (wanderOffsetSeconds - past);
            const float delay = static_cast<float>(std::max(2.5, time * fs + deviation * fs));

            float* io[2] = { &left, &right };

            for (size_t c = 0; c < 2; ++c)
            {
                // The jitter influence gives each side its own delay.
                jitterNow[c] += jitterStep[c];
                const float delayC = std::max(2.5f, delay + jitterNow[c]);

                const float in = *io[c];
                const float first = lines[c].read(delayC);

                // The feedback comes from a slightly different place on the tape, so the
                // second and later repeats drift against the first by the stretch each time.
                const double spacing = stretch + looseNow;
                const float feedbackTap = std::abs(spacing) < 1.0e-9 ? first : lines[c].read(delayC * static_cast<float>(1.0 + spacing));

                float taps = first;

                if (settings.thickness > 0.0)
                {
                    const float a = lines[c].read(static_cast<float>(echoExtraTapA) * delayC);
                    const float b = lines[c].read(static_cast<float>(echoExtraTapB) * delayC);
                    taps += static_cast<float>(settings.thickness) * (0.6f * a + 0.35f * b);
                }

                // Feedback path: each pass loses top, is saturated a little, loses
                // any DC, and is limited. The loop gain is below 1 at every frequency.
                double v = static_cast<double>(feedbackTap);

                loopState[c] += loopCoef * (v - loopState[c]);
                v = loopState[c];

                v = std::tanh(echoLoopDrive * v) / echoLoopDrive;

                const double blocked = v - dcX1[c] + dcCoef * dcY1[c];
                dcX1[c] = v;
                dcY1[c] = blocked;

                float fed = driftloom::softClip(static_cast<float>(blocked * settings.feedback));

                if (std::abs(fed) < 1.0e-15f)
                    fed = 0.0f;

                lines[c].write(in + fed);

                // The ghost is not fed back. It is the same recording, bleeding.
                float ghost = lines[c].read(bleedSamples);

                bleedState[c] += bleedCoef * (static_cast<double>(ghost) - bleedState[c]);
                ghost = bleedAllpass[c][1].process(bleedAllpass[c][0].process(static_cast<float>(bleedState[c])));

                *io[c] = in + static_cast<float>(wetGain) * taps * flutterGain[c] + static_cast<float>(settings.bleed) * ghost;
            }
        }

        const EchoSettings& currentSettings() const noexcept { return settings; }

    private:
        void restart(std::uint64_t seed) noexcept
        {
            influenceRng.reseed(seed ^ 0x1B873593CC9E2D51ull);

            for (auto& w : flutterWalk) w.reset();
            for (auto& w : jitterWalk) w.reset();

            looseRng.reseed(seed ^ 0x2545F4914F6CDD1Dull);
            looseWalk.reset();
            looseSmoothed = looseTarget;
            looseGoal = looseNow = 0.0;

            flutterGain = { 1.0f, 1.0f };
            jitterNow = { 0.0f, 0.0f };
            jitterStep = { 0.0f, 0.0f };
            flutterSmoothed = flutterTarget;
            jitterSmoothed = jitterTarget;

            for (auto& line : lines)
                line.clear();

            std::fill(history.begin(), history.end(), 0.0f);
            historyWrite = 0;
            counter = 0;
            smoothedKnob = targetKnob;
            stretchTarget = stretch = paceMapping(targetPace).repeatStretch;
            settings = echoMapping(smoothedKnob);
            time = targetTime = settings.timeSeconds;
            loopState = { 0.0, 0.0 };
            bleedState = { 0.0, 0.0 };

            for (auto& pair : bleedAllpass)
                for (auto& a : pair)
                    a.clear();

            dcX1 = { 0.0, 0.0 };
            dcY1 = { 0.0, 0.0 };
            updateDerived();
        }

        void updateDerived() noexcept
        {
            loopCoef = 1.0 - std::exp(-6.283185307179586 * settings.loopHz / fs);
            wetGain = std::pow(10.0, settings.wetDb / 20.0);
        }

        void controlStep() noexcept
        {
            smoothedKnob += knobCoef * (targetKnob - smoothedKnob);
            stretchTarget = paceMapping(targetPace).repeatStretch;

            // Influences. Nothing is drawn from the generator unless one is on.
            flutterSmoothed += knobCoef * (flutterTarget - flutterSmoothed);
            jitterSmoothed += knobCoef * (jitterTarget - jitterSmoothed);
            looseSmoothed += knobCoef * (looseTarget - looseSmoothed);

            if (std::abs(looseSmoothed) > 1.0e-6)
            {
                const double mag = std::abs(looseSmoothed);
                const bool forward = looseSmoothed > 0.0;

                looseWalk.setCornerHz(forward ? 0.3 : 0.08, static_cast<double>(echoControlInterval) / fs);
                looseGoal = (forward ? 0.0022 : 0.006) * mag * std::max(-2.5, std::min(2.5, looseWalk.step(looseRng)));
            }
            else
            {
                looseGoal = 0.0;
            }

            const double stepSeconds = static_cast<double>(echoControlInterval) / fs;

            for (size_t c = 0; c < 2; ++c)
            {
                if (std::abs(flutterSmoothed) > 1.0e-6)
                {
                    flutterWalk[c].setCornerHz(flutterSmoothed > 0.0 ? 0.8 : 5.0, stepSeconds);
                    flutterGain[c] = static_cast<float>(std::max(0.2, 1.0 + 0.12 * std::abs(flutterSmoothed) * flutterWalk[c].step(influenceRng)));
                }
                else
                {
                    flutterGain[c] = 1.0f;
                }

                float target = 0.0f;

                if (std::abs(jitterSmoothed) > 1.0e-6)
                {
                    const double mag = std::abs(jitterSmoothed);

                    jitterWalk[c].setCornerHz(jitterSmoothed > 0.0 ? 4.0 : 0.6, stepSeconds);

                    const double side = c == 0 ? 1.0 : -1.0;
                    target = static_cast<float>((side * 0.05e-3 * mag + 0.015e-3 * mag * jitterWalk[c].step(influenceRng)) * fs);
                }

                jitterStep[c] = (target - jitterNow[c]) / static_cast<float>(echoControlInterval);
            }

            settings = echoMapping(smoothedKnob);
            targetTime = settings.timeSeconds;
            updateDerived();
        }

        double fs = 48000.0;
        double knobCoef = 0.01;
        double glideCoef = 0.0001;
        double maxStep = 1.0e-5;
        double dcCoef = 0.998;

        double stretchCoef = 0.001;
        double targetPace = 0.0;
        double stretch = 0.0;
        double stretchTarget = 0.0;

        Rng influenceRng;
        Rng looseRng;
        SmoothWalk looseWalk;
        double looseTarget = 0.0, looseSmoothed = 0.0, looseGoal = 0.0, looseNow = 0.0, looseCoef = 0.001;
        std::array<OrnsteinUhlenbeck, 2> flutterWalk;
        std::array<SmoothWalk, 2> jitterWalk;
        double flutterTarget = 0.0, flutterSmoothed = 0.0, jitterTarget = 0.0, jitterSmoothed = 0.0;
        std::array<float, 2> flutterGain { 1.0f, 1.0f }, jitterNow { 0.0f, 0.0f }, jitterStep { 0.0f, 0.0f };

        double targetKnob = 0.0;
        double smoothedKnob = 0.0;
        int counter = 0;

        EchoSettings settings = echoMapping(0.0);
        double time = echoCentreSeconds;
        double targetTime = echoCentreSeconds;
        double loopCoef = 0.5;
        double wetGain = 0.08;

        std::array<DelayLine, 2> lines;
        std::vector<float> history;
        int historyMask = 0;
        int historyWrite = 0;

        std::array<double, 2> loopState { 0.0, 0.0 };
        std::array<double, 2> bleedState { 0.0, 0.0 };
        std::array<std::array<BleedAllpass, 2>, 2> bleedAllpass;
        float bleedSamples = 26400.0f;
        double bleedCoef = 0.2;
        std::array<double, 2> dcX1 { 0.0, 0.0 }, dcY1 { 0.0, 0.0 };
    };
}
