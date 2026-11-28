#pragma once

// WANDER: the movement of the recording medium.
//
// Pitch comes from the rate of change of a delay (varispeed read). The delay
// offset is bounded, so pitch can only average to zero over time and the
// sound never settles into a fixed detune.
//
// Speed deviation is built from three random signals with no repeating
// cycle: a slow drift, a wow band whose corner moves with the knob, and a
// small flutter. The speed is integrated into the delay offset with a leak,
// and the offset is limited with tanh so it can never leave +/- 30 ms.
//
// This file uses only the C++ standard library.

#include <array>
#include <cmath>
#include "DspCommon.h"
#include "OrganicMod.h"
#include "Pace.h"
#include "Travel.h"

namespace driftloom
{
    constexpr double wanderBaseDelaySeconds = 0.032;     // also the reported latency
    constexpr double wanderMaxExcursionSeconds = 0.030;  // hard bound on the offset
    constexpr double wanderLeakSeconds = 15.0;           // time the integrator forgets over
    constexpr double wanderDriftHz = 0.01;
    constexpr double wanderFlutterHz = 9.0;
    constexpr int wanderControlInterval = 32;            // samples per modulation step
    constexpr double wanderKnobSmoothSeconds = 0.05;
    constexpr double centsPerSpeedFraction = 1731.2340490667560;  // 1200 / ln 2
    constexpr double influenceCap = 1.5;                         // strongest influence a hook is asked to give

    //==========================================================================
    // Knob position p, -1 (7 o'clock) to +1 (5 o'clock), 0 at 12 o'clock.
    struct WanderSettings
    {
        double wowHz;          // corner of the wow band
        double driftCents;     // RMS of the slow drift
        double wowCents;       // RMS of the wow band
        double flutterCents;   // RMS of the flutter
    };

    inline WanderSettings wanderMapping(double p) noexcept
    {
        constexpr WanderSettings negative { 0.08, 1.62, 5.13, 0.0675 };
        constexpr WanderSettings centre   { 0.70, 0.675, 2.295, 0.2025 };
        constexpr WanderSettings positive { 2.00, 0.405, 4.9275, 0.81 };

        p = std::max(-1.0, std::min(1.0, p));

        const WanderSettings& far = p < 0.0 ? negative : positive;
        const double u = effectTravel(std::abs(p));   // 0 to 1.25, see Travel.h

        const auto lerp = [u](double a, double b) { return a + (b - a) * u; };

        WanderSettings s;
        s.wowHz = centre.wowHz * std::pow(far.wowHz / centre.wowHz, u);
        s.driftCents = lerp(centre.driftCents, far.driftCents);
        s.wowCents = lerp(centre.wowCents, far.wowCents);
        s.flutterCents = lerp(centre.flutterCents, far.flutterCents);

        return s;
    }

    //==========================================================================
    // The modulation only: no audio. Tests use it to run simulated hours.
    class WanderMotion
    {
    public:
        void prepare(double sampleRate, std::uint64_t seed)
        {
            stepSeconds = static_cast<double>(wanderControlInterval) / sampleRate;
            knobCoef = 1.0 - std::exp(-stepSeconds / wanderKnobSmoothSeconds);

            for (size_t i = 0; i < movementEchoes.size(); ++i)
                movementEchoes[i].prepare(stepSeconds, seed ^ (0x7E57EC40ull + i * 0x9E3779B9ull));

            movementGrain.prepare(stepSeconds, seed ^ 0x6A09E667F3BCC908ull);

            reset(seed);
        }

        void reset(std::uint64_t seed)
        {
            rng.reseed(seed);
            drift.reset();
            wow.reset();
            flutter.reset();
            leakyOffset = 0.0;
            offset = 0.0;
            lastCents = 0.0;
            smoothedKnob = targetKnob;
            smoothedPace = targetPace;
            stickSmoothed = stickTarget;
            stickKick = stickEnvelope = 0.0;
            slewDrift.reset();
            slewWow.reset();
            slewFlutter.reset();

            for (size_t i = 0; i < movementEchoes.size(); ++i)
                movementEchoes[i].reset(seed ^ (0x7E57EC40ull + i * 0x9E3779B9ull));

            movementGrain.reset(seed ^ 0x6A09E667F3BCC908ull);

            drift.setCornerHz(wanderDriftHz, stepSeconds);
            flutter.setCornerHz(wanderFlutterHz, stepSeconds);
            wow.setCornerHz(wanderMapping(smoothedKnob).wowHz, stepSeconds);
        }

        // p from -1 to +1.
        void setKnob(double p) noexcept { targetKnob = std::max(-1.0, std::min(1.0, p)); }

        // Pace knob position, -1 to +1. See Pace.h.
        void setPaceKnob(double p) noexcept { targetPace = std::max(-1.0, std::min(1.0, p)); }

        // Multiplies all pitch movement. 1 is normal. Tests use 0 to freeze
        // the movement and check the fixed delay.
        void setMotionScale(double scale) noexcept { motionScale = scale; }

        // Influence from Tremor (Wander turned negative): stick-slip jerks in the speed.
        // n runs -1.5 to +1.5. Positive gives small quick jerks, negative gives rarer, larger, slower slips.
        void setStickSlip(double n) noexcept { stickTarget = std::max(-influenceCap, std::min(influenceCap, n)); }

        // Influences from the Pace relationships. Each runs -1.5 to +1.5 and does exactly nothing at 0.
        //   Movement echo, borrowed by Pace from Echo: the slewed movement is heard again later. See Pace.h.
        void setMovementEcho(double n) noexcept { for (auto& e : movementEchoes) e.setInfluence(n); }

        //   Movement grain, borrowed by Pace from Dust: fine quick nudges in the movement. See Pace.h.
        void setMovementGrain(double n) noexcept { movementGrain.setInfluence(n); }

        // Advance one control step. Returns the delay offset in seconds
        // (positive means more delay, so lower pitch).
        double step() noexcept
        {
            smoothedKnob += knobCoef * (targetKnob - smoothedKnob);

            const WanderSettings s = wanderMapping(smoothedKnob);

            wow.setCornerHz(s.wowHz, stepSeconds);

            smoothedPace += knobCoef * (targetPace - smoothedPace);

            double xDrift = drift.step(rng), xWow = wow.step(rng), xFlutter = flutter.step(rng);

            // Pace: let the movement rise and fall at different speeds. Each part keeps its size.
            const PaceSettings pace = paceMapping(smoothedPace);

            if (pace.active)
            {
                const double tau = 0.5 * (pace.attackSeconds + pace.releaseSeconds);

                for (auto* slew : { &slewDrift, &slewWow, &slewFlutter })
                {
                    slew->setTimes(pace.attackSeconds, pace.releaseSeconds, stepSeconds);
                    slew->setMeanTime(paceMeanSeconds, stepSeconds);
                }

                xDrift = slewDrift.process(xDrift) * paceCompensation(wanderDriftHz, tau);
                xWow = slewWow.process(xWow) * paceCompensation(s.wowHz, tau);
                xFlutter = slewFlutter.process(xFlutter) * paceCompensation(wanderFlutterHz, tau);
            }
            else
            {
                slewDrift.follow(xDrift);
                slewWow.follow(xWow);
                slewFlutter.follow(xFlutter);
            }

            // Influences from Pace's relationships. Each returns its input untouched when it is off.
            xDrift = movementEchoes[0].process(xDrift);
            xWow = movementEchoes[1].process(xWow);
            xFlutter = movementEchoes[2].process(xFlutter);

            {
                const double grain = movementGrain.step();

                xDrift += grain;
                xWow += grain;
                xFlutter += grain;
            }

            // Influence: stick-slip jerks. Nothing is drawn from the random generator unless
            // the influence is on, so with it off the movement is exactly as before.
            stickSmoothed += knobCoef * (stickTarget - stickSmoothed);

            double stickCents = 0.0;

            if (std::abs(stickSmoothed) > 1.0e-6)
            {
                const double mag = std::abs(stickSmoothed);
                const bool lively = stickSmoothed > 0.0;
                const double rate = (lively ? 3.0 : 0.8) * mag;           // jerks per second
                const double amplitude = (lively ? 1.2 : 3.0) * mag;      // cents
                const double decay = lively ? 0.060 : 0.250;              // seconds

                if (PoissonEvents::step(rng, PoissonEvents::probability(rate, stepSeconds)))
                    stickKick += amplitude * (rng.uniform() < 0.5 ? -1.0 : 1.0) * std::exp(0.4 * rng.gaussian());

                stickKick *= std::exp(-stepSeconds / decay);
                stickEnvelope += (stickKick - stickEnvelope) * (1.0 - std::exp(-stepSeconds / 0.006));
                stickCents = stickEnvelope;
            }
            else
            {
                stickKick = stickEnvelope = 0.0;
            }

            const double cents = motionScale * (s.driftCents * xDrift
                                              + s.wowCents * xWow
                                              + s.flutterCents * xFlutter
                                              + stickCents);

            const double speed = cents / centsPerSpeedFraction;

            // Slower playback means a longer delay.
            leakyOffset += (-speed - leakyOffset / wanderLeakSeconds) * stepSeconds;

            const double next = softBound(leakyOffset, wanderMaxExcursionSeconds);

            // Pitch implied by the change in delay, in cents.
            const double slope = (next - offset) / stepSeconds;
            lastCents = 1200.0 * std::log2(1.0 - slope);

            offset = next;

            return offset;
        }

        // The stick-slip influence's contribution to the pitch right now, in cents.
        double stickCentsNow() const noexcept { return stickEnvelope; }

        double currentOffset() const noexcept { return offset; }
        double lastPitchCents() const noexcept { return lastCents; }
        double stepDuration() const noexcept { return stepSeconds; }
        double smoothedKnobPosition() const noexcept { return smoothedKnob; }

    private:
        Rng rng;
        OrnsteinUhlenbeck drift, wow, flutter;

        double stepSeconds = 0.0007;
        double knobCoef = 0.01;
        double targetKnob = 0.0;
        double smoothedKnob = 0.0;
        double motionScale = 1.0;
        double targetPace = 0.0;
        double smoothedPace = 0.0;
        double stickTarget = 0.0, stickSmoothed = 0.0, stickKick = 0.0, stickEnvelope = 0.0;
        AsymmetricSlew slewDrift, slewWow, slewFlutter;
        std::array<MovementEcho, 3> movementEchoes;
        MovementGrain movementGrain;
        double leakyOffset = 0.0;
        double offset = 0.0;
        double lastCents = 0.0;
    };

    //==========================================================================
    // Stereo varispeed delay. Both channels share one transport, so the
    // movement is common to left and right. Later modules add small
    // differences between channels.
    class WanderEngine
    {
    public:
        void prepare(double sampleRate, std::uint64_t seed)
        {
            fs = sampleRate;
            baseSamples = static_cast<int>(std::lround(wanderBaseDelaySeconds * sampleRate));

            const int size = baseSamples
                           + static_cast<int>(wanderMaxExcursionSeconds * sampleRate) + 16;

            for (auto& d : lines)
                d.prepare(size);

            motion.prepare(sampleRate, seed);
            engineCoef = 1.0 - std::exp(-static_cast<double>(wanderControlInterval) / (0.05 * sampleRate));
            restartInfluences(seed);
            counter = 0;
            offsetSamples = 0.0f;
            offsetStep = 0.0f;
        }

        void reset(std::uint64_t seed)
        {
            for (auto& d : lines)
                d.clear();

            motion.reset(seed);
            restartInfluences(seed);
            counter = 0;
            offsetSamples = 0.0f;
            offsetStep = 0.0f;
        }

        void setKnob(double p) noexcept { motion.setKnob(p); }
        void setMotionScale(double scale) noexcept { motion.setMotionScale(scale); }
        void setPaceKnob(double p) noexcept { motion.setPaceKnob(p); }

        // Influences. Each runs -1.5 to +1.5 and does exactly nothing at 0.
        //   Stick-slip jerks in the speed, borrowed from Tremor.
        void setStickSlip(double n) noexcept { motion.setStickSlip(n); }

        //   Pace borrows from Echo: the movement is heard again, later and fainter (see Pace.h).
        void setMovementEcho(double n) noexcept { motion.setMovementEcho(n); }

        //   Pace borrows from Dust: fine quick nudges are added to the movement (see Pace.h).
        void setMovementGrain(double n) noexcept { motion.setMovementGrain(n); }

        //   The tone follows the speed, borrowed from Age: a gentle low-pass near 9 kHz whose cutoff
        //   moves by up to 1 kHz with the pitch. Positive n brightens as the pitch rises, negative darkens.
        void setToneFollowsSpeed(double n) noexcept { toneTarget = std::max(-influenceCap, std::min(influenceCap, n)); }

        //   A tiny independent pitch drift on each channel, borrowed by Age from Wander. It blurs the
        //   image: under 1 cent, a delay difference of about 0.04 ms. Positive n is quicker, negative slower.
        void setChannelDrift(double n) noexcept { driftTarget = std::max(-influenceCap, std::min(influenceCap, n)); }

        double toneCutoffHz() const noexcept { return toneCutoff; }
        double channelDriftSeconds(int channel) const noexcept { return static_cast<double>(driftSamples[static_cast<size_t>(channel)]) / fs; }

        int latencySamples() const noexcept { return baseSamples; }

        void processStereo(float& left, float& right) noexcept
        {
            if (counter == 0)
            {
                const float target = static_cast<float>(motion.step() * fs);

                offsetStep = (target - offsetSamples) / static_cast<float>(wanderControlInterval);
                counter = wanderControlInterval;

                influenceStep();
            }

            offsetSamples += offsetStep;
            driftSamples[0] += driftStep[0];
            driftSamples[1] += driftStep[1];
            --counter;

            const float base = static_cast<float>(baseSamples) + offsetSamples;

            // Never closer than 2.5 samples, which the interpolator needs.
            float outL = lines[0].read(std::max(2.5f, base + driftSamples[0]));
            float outR = lines[1].read(std::max(2.5f, base + driftSamples[1]));

            lines[0].write(left);
            lines[1].write(right);

            if (toneMix > 0.0f)
            {
                toneState[0] += toneCoef * (outL - toneState[0]);
                toneState[1] += toneCoef * (outR - toneState[1]);
                outL += toneMix * (toneState[0] - outL);
                outR += toneMix * (toneState[1] - outR);
            }
            else
            {
                toneState[0] = outL;
                toneState[1] = outR;
            }

            left = outL;
            right = outR;
        }

        const WanderMotion& modulation() const noexcept { return motion; }

        // The delay offset in use at this sample, in seconds (positive means more delay).
        // Echo follows it, so its repeats travel on the same transport.
        double currentOffsetSeconds() const noexcept { return static_cast<double>(offsetSamples) / fs; }

    private:
        void restartInfluences(std::uint64_t seed) noexcept
        {
            driftRng.reseed(seed ^ 0x5851F42D4C957F2Dull);
            driftWalk[0].reset();
            driftWalk[1].reset();
            driftSamples = { 0.0f, 0.0f };
            driftStep = { 0.0f, 0.0f };
            toneSmoothed = toneTarget;
            driftSmoothed = driftTarget;
            toneMix = 0.0f;
            toneState = { 0.0f, 0.0f };
            toneCutoff = 9000.0;
        }

        // Runs with each modulation step. Smooths the two influences and sets what they do.
        void influenceStep() noexcept
        {
            toneSmoothed += engineCoef * (toneTarget - toneSmoothed);
            driftSmoothed += engineCoef * (driftTarget - driftSmoothed);

            if (std::abs(toneSmoothed) > 1.0e-6)
            {
                const double mag = std::abs(toneSmoothed);
                const double cents = std::max(-1.0, std::min(1.0, motion.lastPitchCents() / 8.0));

                toneCutoff = 9000.0 + (toneSmoothed > 0.0 ? 1.0 : -1.0) * cents * 1000.0 * mag;
                toneCoef = static_cast<float>(1.0 - std::exp(-6.283185307179586 * toneCutoff / fs));
                toneMix = static_cast<float>(0.5 * std::min(1.0, mag));
            }
            else
            {
                toneMix = 0.0f;
            }

            const double stepSeconds = static_cast<double>(wanderControlInterval) / fs;

            for (size_t c = 0; c < 2; ++c)
            {
                float target = 0.0f;

                if (std::abs(driftSmoothed) > 1.0e-6)
                {
                    const double mag = std::abs(driftSmoothed);

                    driftWalk[c].setCornerHz(driftSmoothed > 0.0 ? 0.5 : 0.15, stepSeconds);
                    target = static_cast<float>(0.04e-3 * mag * driftWalk[c].step(driftRng) * fs);
                }

                driftStep[c] = (target - driftSamples[c]) / static_cast<float>(wanderControlInterval);
            }
        }

        double fs = 48000.0;
        int baseSamples = 1536;
        int counter = 0;
        float offsetSamples = 0.0f;
        float offsetStep = 0.0f;
        double engineCoef = 0.01;

        double toneTarget = 0.0, toneSmoothed = 0.0, toneCutoff = 9000.0;
        float toneCoef = 0.5f, toneMix = 0.0f;
        std::array<float, 2> toneState { 0.0f, 0.0f };

        double driftTarget = 0.0, driftSmoothed = 0.0;
        Rng driftRng;
        std::array<SmoothWalk, 2> driftWalk;
        std::array<float, 2> driftSamples { 0.0f, 0.0f }, driftStep { 0.0f, 0.0f };

        std::array<DelayLine, 2> lines;
        WanderMotion motion;
    };
}
