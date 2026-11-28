#pragma once

// TREMOR: the behaviour of the machine.
//
// Small fluctuations in amplitude, stereo balance and timing of the signal
// that is already there. Wander owns pitch, so Tremor must not add a second
// pitch wobble. Its timing deviation is slope-limited: no channel's delay
// may change faster than 0.05% (about 0.9 cent), a hard guarantee, so any
// pitch effect is indirect and below one cent.
//
//   7 o'clock   heavy and loose. Level sags after loud passages and recovers
//               over about a second. The two channels drift slowly apart.
//   12 o'clock  almost imperceptible variation.
//   5 o'clock   lively. Faster, larger level and stereo movement, still smooth.
//
// This file uses only the C++ standard library.

#include <algorithm>
#include <array>
#include <cmath>
#include "DspCommon.h"
#include "OrganicMod.h"
#include "Pace.h"
#include "Travel.h"

namespace driftloom
{
    constexpr double tremorBaseDelaySeconds = 0.0006;     // adds to the reported latency
    constexpr double tremorCommonCapSeconds = 0.0002;     // timing shared by both channels
    constexpr double tremorStereoCapSeconds = 0.0005;     // difference between channels
    constexpr double tremorLevelCapDb = 2.5;              // difference between channels
    constexpr double tremorAmpCapDb = 2.0;                // level movement of both channels
    constexpr double tremorMaxSlope = 0.0005;             // 0.05% of speed, about 0.9 cent
    constexpr int tremorControlInterval = 32;             // samples per modulation step
    constexpr double tremorKnobSmoothSeconds = 0.05;
    constexpr double tremorSagAttackSeconds = 0.08;
    constexpr double tremorSagReleaseSeconds = 1.2;       // recovery over about a second
    constexpr double tremorSagReference = 0.25;           // level where the sag is nearly full

    //==========================================================================
    // Knob position p, -1 (7 o'clock) to +1 (5 o'clock), 0 at 12 o'clock.
    // Values are RMS (standard deviation) except sagDb, which is the largest sag.
    struct TremorSettings
    {
        double ampDb, ampHz;               // level movement of both channels
        double levelDb, levelHz;           // left against right level
        double stereoTime, stereoHz;       // left against right timing, seconds
        double commonTime, commonHz;       // timing shared by both, seconds
        double sagDb;                      // level sag after loud passages
    };

    inline TremorSettings tremorMapping(double p) noexcept
    {
        constexpr TremorSettings negative { 0.135, 0.20, 0.2025, 0.10, 170.0e-6, 0.05, 33.0e-6, 0.05, 1.9 };
        constexpr TremorSettings centre   { 0.0473, 0.60, 0.0446, 0.30, 7.0e-6, 0.15, 7.0e-6, 0.20, 0.0 };
        constexpr TremorSettings positive { 0.54, 2.50, 0.675, 0.80, 67.0e-6, 0.30, 50.0e-6, 0.40, 0.0 };

        p = std::max(-1.0, std::min(1.0, p));

        const TremorSettings& far = p < 0.0 ? negative : positive;
        const double u = effectTravel(std::abs(p));   // 0 to 1.25, see Travel.h

        // Sizes and corner frequencies change by large factors between centre and
        // the ends, so they move geometrically: the first part of the knob travel
        // changes them gently, which suits a centre that must stay almost imperceptible.
        const auto lerp = [u](double a, double b) { return a + (b - a) * u; };
        const auto geometric = [u](double a, double b) { return a * std::pow(b / a, u); };

        TremorSettings s;
        const auto size = [u](double a, double b) { return travelSize(a, b, u); };

        s.ampDb = size(centre.ampDb, far.ampDb);
        s.ampHz = geometric(centre.ampHz, far.ampHz);
        s.levelDb = size(centre.levelDb, far.levelDb);
        s.levelHz = geometric(centre.levelHz, far.levelHz);
        s.stereoTime = size(centre.stereoTime, far.stereoTime);
        s.stereoHz = geometric(centre.stereoHz, far.stereoHz);
        s.commonTime = size(centre.commonTime, far.commonTime);
        s.commonHz = geometric(centre.commonHz, far.commonHz);
        s.sagDb = lerp(centre.sagDb, far.sagDb);

        return s;
    }

    //==========================================================================
    struct TremorFrame
    {
        double gainL, gainR;     // linear
        double delayL, delayR;   // seconds added to the base delay
    };

    // The modulation only: no audio. Tests use it directly.
    class TremorMotion
    {
    public:
        void prepare(double sampleRate, std::uint64_t seed)
        {
            stepSeconds = static_cast<double>(tremorControlInterval) / sampleRate;
            knobCoef = 1.0 - std::exp(-stepSeconds / tremorKnobSmoothSeconds);
            slowCoef = 1.0 - std::exp(-6.283185307179586 * 0.5 * stepSeconds);   // 0.5 Hz

            for (size_t i = 0; i < movementEchoes.size(); ++i)
                movementEchoes[i].prepare(stepSeconds, seed ^ (0x1F83D9ABull + i * 0x85EBCA6Bull));

            movementGrain.prepare(stepSeconds, seed ^ 0x510E527FADE682D1ull);

            reset(seed);
        }

        void reset(std::uint64_t seed)
        {
            // A different stream from Wander's, so the two are independent.
            rng.reseed(seed ^ 0xA5A5A5A55A5A5A5Aull);
            ampWalk.reset();
            levelWalk.reset();
            stereoWalk.reset();
            commonWalk.reset();
            delayL = delayR = 0.0;
            smoothedKnob = targetKnob;
            smoothedPace = targetPace;
            influenceSmoothed = influenceTarget;
            slowWander = 0.0;

            for (auto& slew : slews)
                slew.reset();

            for (size_t i = 0; i < movementEchoes.size(); ++i)
                movementEchoes[i].reset(seed ^ (0x1F83D9ABull + i * 0x85EBCA6Bull));

            movementGrain.reset(seed ^ 0x510E527FADE682D1ull);
        }

        void setKnob(double p) noexcept { targetKnob = std::max(-1.0, std::min(1.0, p)); }

        // Pace knob position, -1 to +1. See Pace.h.
        void setPaceKnob(double p) noexcept { targetPace = std::max(-1.0, std::min(1.0, p)); }

        // Influence from Wander (Tremor turned negative): the timing deviation follows the slow
        // part of Wander's speed. n runs -1.5 to +1.5 and does exactly nothing at 0.
        void setWanderInfluence(double n) noexcept { influenceTarget = std::max(-1.5, std::min(1.5, n)); }

        // Influences from the Pace relationships. Each runs -1.5 to +1.5 and does exactly nothing at 0.
        //   Movement echo, borrowed by Pace from Echo: the slewed movement is heard again later. See Pace.h.
        void setMovementEcho(double n) noexcept { for (auto& e : movementEchoes) e.setInfluence(n); }

        //   Movement grain, borrowed by Pace from Dust: fine quick nudges in the movement. See Pace.h.
        void setMovementGrain(double n) noexcept { movementGrain.setInfluence(n); }

        // Multiplies the random fluctuations. 1 is normal. Tests use 0 to
        // freeze them and check the fixed delay. The sag is not scaled.
        void setMotionScale(double scale) noexcept { motionScale = scale; }

        // envelope is the signal level (0 to 1) from the audio path.
        // wanderCents is Wander's pitch movement right now. Only the influence uses it.
        TremorFrame step(double envelope, double wanderCents = 0.0) noexcept
        {
            smoothedKnob += knobCoef * (targetKnob - smoothedKnob);

            const TremorSettings s = tremorMapping(smoothedKnob);

            ampWalk.setCornerHz(s.ampHz, stepSeconds);
            levelWalk.setCornerHz(s.levelHz, stepSeconds);
            stereoWalk.setCornerHz(s.stereoHz, stepSeconds);
            commonWalk.setCornerHz(s.commonHz, stepSeconds);

            smoothedPace += knobCoef * (targetPace - smoothedPace);

            double streams[4] = { ampWalk.step(rng), levelWalk.step(rng), stereoWalk.step(rng), commonWalk.step(rng) };
            const double corners[4] = { s.ampHz, s.levelHz, s.stereoHz, s.commonHz };

            // Pace: let each stream rise and fall at different speeds, keeping its size.
            const PaceSettings pace = paceMapping(smoothedPace);

            for (size_t i = 0; i < 4; ++i)
            {
                if (pace.active)
                {
                    slews[i].setTimes(pace.attackSeconds, pace.releaseSeconds, stepSeconds);
                    slews[i].setMeanTime(paceMeanSeconds, stepSeconds);
                    streams[i] = slews[i].process(streams[i])
                               * paceCompensation(corners[i], 0.5 * (pace.attackSeconds + pace.releaseSeconds));
                }
                else
                {
                    slews[i].follow(streams[i]);
                }
            }

            // Influences from Pace's relationships. Each returns its input untouched when it is off.
            {
                const double grain = movementGrain.step();

                for (size_t i = 0; i < 4; ++i)
                    streams[i] = movementEchoes[i].process(streams[i]) + grain;
            }

            const double ampDb = softBound(motionScale * s.ampDb * streams[0], tremorAmpCapDb);
            const double levelDb = softBound(motionScale * s.levelDb * streams[1], tremorLevelCapDb);
            const double stereo = softBound(motionScale * s.stereoTime * streams[2], tremorStereoCapSeconds);
            // Influence: the timing follows the slow part of Wander's speed, 12 microseconds per cent.
            // The slope limit below still holds, so this can never become a second pitch wobble.
            influenceSmoothed += knobCoef * (influenceTarget - influenceSmoothed);
            slowWander += slowCoef * (wanderCents - slowWander);

            const double followed = std::abs(influenceSmoothed) > 1.0e-6 ? influenceSmoothed * 12.0e-6 * slowWander : 0.0;

            const double common = softBound(motionScale * s.commonTime * streams[3] + followed, tremorCommonCapSeconds);

            // Level sags after loud passages and recovers as the envelope falls.
            const double sagDb = -s.sagDb * std::tanh(envelope / tremorSagReference);

            const double totalDb = ampDb + sagDb;

            TremorFrame frame;
            frame.gainL = std::pow(10.0, (totalDb + 0.5 * levelDb) / 20.0);
            frame.gainR = std::pow(10.0, (totalDb - 0.5 * levelDb) / 20.0);

            // Each channel's delay may move by at most 0.05% of the time that passes.
            const double maxMove = tremorMaxSlope * stepSeconds;

            delayL += std::max(-maxMove, std::min(maxMove, (common + 0.5 * stereo) - delayL));
            delayR += std::max(-maxMove, std::min(maxMove, (common - 0.5 * stereo) - delayR));

            frame.delayL = delayL;
            frame.delayR = delayR;

            return frame;
        }

        double stepDuration() const noexcept { return stepSeconds; }

    private:
        Rng rng;
        OrnsteinUhlenbeck ampWalk, levelWalk, stereoWalk, commonWalk;

        double stepSeconds = 0.0007;
        double knobCoef = 0.01;
        double targetKnob = 0.0;
        double smoothedKnob = 0.0;
        double motionScale = 1.0;
        double targetPace = 0.0;
        double smoothedPace = 0.0;
        double influenceTarget = 0.0, influenceSmoothed = 0.0, slowWander = 0.0, slowCoef = 0.01;
        std::array<AsymmetricSlew, 4> slews;
        std::array<MovementEcho, 4> movementEchoes;
        MovementGrain movementGrain;
        double delayL = 0.0;
        double delayR = 0.0;
    };

    //==========================================================================
    // Stereo effect: a short delay per channel with level control. The delay
    // gives the timing and stereo movement, the gain gives the level movement.
    class TremorEngine
    {
    public:
        void prepare(double sampleRate, std::uint64_t seed)
        {
            fs = sampleRate;
            baseSamples = static_cast<int>(std::lround(tremorBaseDelaySeconds * sampleRate));

            for (auto& d : lines)
                d.prepare(baseSamples * 2 + 16);

            follower.prepare(sampleRate, tremorSagAttackSeconds, tremorSagReleaseSeconds);
            motion.prepare(sampleRate, seed);
            restart();
        }

        void reset(std::uint64_t seed)
        {
            for (auto& d : lines)
                d.clear();

            follower.reset();
            motion.reset(seed);
            restart();
        }

        void setKnob(double p) noexcept { motion.setKnob(p); }
        void setMotionScale(double scale) noexcept { motion.setMotionScale(scale); }
        void setPaceKnob(double p) noexcept { motion.setPaceKnob(p); }

        // Influence from Wander (see TremorMotion), and the pitch movement it follows.
        void setWanderInfluence(double n) noexcept { motion.setWanderInfluence(n); }

        // Pace borrows from Echo and from Dust (see Pace.h and TremorMotion).
        void setMovementEcho(double n) noexcept { motion.setMovementEcho(n); }
        void setMovementGrain(double n) noexcept { motion.setMovementGrain(n); }
        void setWanderCents(double cents) noexcept { wanderCents = cents; }

        int latencySamples() const noexcept { return baseSamples; }

        void processStereo(float& left, float& right) noexcept
        {
            follower.process(std::max(std::abs(left), std::abs(right)));

            if (counter == 0)
            {
                const TremorFrame f = motion.step(follower.current(), wanderCents);
                const float inverse = 1.0f / static_cast<float>(tremorControlInterval);

                gainStepL = (static_cast<float>(f.gainL) - gainL) * inverse;
                gainStepR = (static_cast<float>(f.gainR) - gainR) * inverse;
                delayStepL = (static_cast<float>(f.delayL * fs) - delayL) * inverse;
                delayStepR = (static_cast<float>(f.delayR * fs) - delayR) * inverse;
                counter = tremorControlInterval;
            }

            gainL += gainStepL;
            gainR += gainStepR;
            delayL += delayStepL;
            delayR += delayStepR;
            --counter;

            const float base = static_cast<float>(baseSamples);
            const float outL = lines[0].read(base + delayL) * gainL;
            const float outR = lines[1].read(base + delayR) * gainR;

            lines[0].write(left);
            lines[1].write(right);

            left = outL;
            right = outR;
        }

        const TremorMotion& modulation() const noexcept { return motion; }

    private:
        void restart() noexcept
        {
            counter = 0;
            gainL = gainR = 1.0f;
            gainStepL = gainStepR = 0.0f;
            delayL = delayR = 0.0f;
            delayStepL = delayStepR = 0.0f;
        }

        double wanderCents = 0.0;
        double fs = 48000.0;
        int baseSamples = 29;
        int counter = 0;

        float gainL = 1.0f, gainR = 1.0f, gainStepL = 0.0f, gainStepR = 0.0f;
        float delayL = 0.0f, delayR = 0.0f, delayStepL = 0.0f, delayStepR = 0.0f;

        std::array<DelayLine, 2> lines;
        EnvelopeFollower follower;
        TremorMotion motion;
    };
}
