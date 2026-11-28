#pragma once

// DUST: the material surrounding the recording.
//
// Adds new sound that was not in the original: surface noise and tape hiss.
// Everything is synthesised, nothing is a recording of real vinyl or tape.
//
//   7 o'clock   crackle. Ticks about 8 times a second and the odd low pop,
//               with the hiss falling away.
//   12 o'clock  a faint hiss and an occasional tiny tick. Barely noticeable.
//   5 o'clock   hiss and more continuous noise, with a few ticks inside it.
//
// Levels follow a deliberately narrow range. Centre is below real cassette or
// vinyl noise, 11 and 1 o'clock are about that level, and the ends are audible
// but not overbearing.
//
// Silence stays silent. Dust only plays while the signal is playing and for
// 3 seconds after it, and then fades. Near either end of the knob it opens
// fully, so crackle or hiss can be a sound in its own right.
//
// This file uses only the C++ standard library.

#include <algorithm>
#include <array>
#include <cmath>
#include "DspCommon.h"
#include "OrganicMod.h"
#include "Travel.h"

namespace driftloom
{
    constexpr int dustControlInterval = 32;
    constexpr double dustKnobSmoothSeconds = 0.05;
    constexpr double dustHoldSeconds = 3.0;             // gate stays open this long after the signal stops
    constexpr double dustGateOpenSeconds = 0.02;
    constexpr double dustGateCloseSeconds = 0.5;
    constexpr double dustActivityThreshold = 0.001;     // -60 dBFS
    constexpr double dustOpenStart = 0.60;              // travel where the knob starts to open the gate
    constexpr double dustOpenEnd = 0.95;                // travel where the gate is fully open
    constexpr double dustHissLowHz = 1200.0;            // hiss band: a first-order high-pass and low-pass
    constexpr double dustHissHighHz = 9000.0;
    constexpr double dustHissWanderDb = 1.2;            // slow level wander, RMS
    constexpr double dustHissWanderHz = 0.3;
    constexpr double dustMaxAmplitudeRatio = 3.0;       // loudest tick or pop against the typical one
    constexpr double dustHissSoftenDb = 7.0;            // how much quieter the top of the hiss range is than it first was
    constexpr double dustBreathDbAtOne = 2.5;           // the hiss breathing from Pace, RMS in dB at influence 1
    constexpr double dustBreathCapDb = 6.0;             // and the most it can ever move the hiss, up or down

    //==========================================================================
    // Knob position p, -1 (7 o'clock) to +1 (5 o'clock), 0 at 12 o'clock.
    struct DustSettings
    {
        double hissDb;       // hiss level, RMS in dBFS
        double tickRate;     // ticks per second
        double tickPeakDb;   // typical tick peak in dBFS
        double popRate;      // pops per second
        double popPeakDb;    // typical pop peak in dBFS
        double openness;     // how far the knob alone opens the gate, 0 to 1
    };

    inline double dustSmoothstep(double a, double b, double x) noexcept
    {
        const double t = std::max(0.0, std::min(1.0, (x - a) / (b - a)));
        return t * t * (3.0 - 2.0 * t);
    }

    inline DustSettings dustMapping(double p) noexcept
    {
        p = std::max(-1.0, std::min(1.0, p));

        const double knobTravel = std::abs(p);
        const double u = effectTravel(knobTravel);   // 0 to 1.25, see Travel.h

        DustSettings s;

        if (p < 0.0)
        {
            s.hissDb = -72.0 - 12.0 * u;
            s.tickRate = travelSize(0.2, 8.0, u);
            s.tickPeakDb = -60.0 + 20.0 * u;
            s.popRate = 0.4 * std::pow(u, 1.5);
            s.popPeakDb = -52.0 + 14.0 * u;
        }
        else
        {
            // 22 dB over the whole travel, bending quickly at first: about -63 at 1 o'clock.
            // The top is then pulled down by up to 7 dB. The pull starts at effect travel 0.2, so 11 and
            // 1 o'clock are exactly where they were, and it grows smoothly: about 6.0 dB at 80% of turn, 7.0 at the end.
            s.hissDb = -72.0 + 22.0 * std::pow(u, 0.6) - dustHissSoftenDb * dustSmoothstep(0.2, 1.25, u);
            s.tickRate = travelSize(0.2, 1.5, u);
            s.tickPeakDb = -60.0 + 12.0 * u;
            s.popRate = 0.0;
            s.popPeakDb = -52.0;
        }

        // The gate follows the knob itself, not the effect travel: it opens from 60% to 95% of turn.
        s.openness = dustSmoothstep(dustOpenStart, dustOpenEnd, knobTravel);

        return s;
    }

    //==========================================================================
    class DustEngine
    {
    public:
        void prepare(double sampleRate, std::uint64_t seed)
        {
            fs = sampleRate;
            knobCoef = 1.0 - std::exp(-static_cast<double>(dustControlInterval) / (dustKnobSmoothSeconds * sampleRate));
            lowCoef = 1.0 - std::exp(-6.283185307179586 * dustHissLowHz / sampleRate);
            highCoef = 1.0 - std::exp(-6.283185307179586 * dustHissHighHz / sampleRate);
            holdSamples = static_cast<long>(dustHoldSeconds * sampleRate);
            gateOpenStep = 1.0 / (dustGateOpenSeconds * sampleRate);
            gateCloseStep = 1.0 / (dustGateCloseSeconds * sampleRate);
            wanderWalk.setCornerHz(dustHissWanderHz, static_cast<double>(dustControlInterval) / sampleRate);

            // Scale the hiss so that its RMS is exactly 1 before the level is applied.
            {
                Rng calibration(99);
                std::array<double, 2> lowState { 0.0, 0.0 }, highState { 0.0, 0.0 };
                double sq = 0;
                const long n = static_cast<long>(2.0 * sampleRate);

                for (long i = 0; i < n; ++i)
                {
                    double x = calibration.gaussian();
                    lowState[0] += lowCoef * (x - lowState[0]);
                    x -= lowState[0];
                    highState[0] += highCoef * (x - highState[0]);

                    if (i > n / 10)
                        sq += highState[0] * highState[0];
                }

                hissNorm = 1.0 / std::sqrt(sq / (0.9 * static_cast<double>(n)));
            }

            reset(seed);
        }

        void reset(std::uint64_t seed)
        {
            rng.reseed(seed ^ 0x3C6EF372FE94F82Bull);
            wanderWalk.reset();
            smoothedKnob = targetKnob;
            influenceSmoothed = influenceTarget;
            paceRng.reseed(seed ^ 0x94D049BB133111EBull);
            paceWalk.reset();
            paceSmoothed = paceTarget;
            breathDb = 0.0;
            settings = dustMapping(smoothedKnob);
            counter = 0;
            gate = 0.0;
            hold = 0;
            hissLow = { 0.0, 0.0 };
            hissHigh = { 0.0, 0.0 };

            for (auto& v : ticks)
                v = Tick {};

            for (auto& v : pops)
                v = Pop {};

            updateDerived();
        }

        void setKnob(double p) noexcept { targetKnob = std::max(-1.0, std::min(1.0, p)); }

        // Influence from Age (Dust turned negative): the ticks follow Age's brightness. n runs -1.5 to +1.5
        // and does exactly nothing at 0. Positive brightens the ticks, up to 0.8 of an octave at 1.
        void setBrightnessInfluence(double n) noexcept { influenceTarget = std::max(-1.5, std::min(1.5, n)); }

        // Influence from Pace (Dust turned positive): the hiss breathes. Its level moves by a smooth, random
        // amount, 2.5 dB RMS at 1 and never more than 6 dB either way. Positive n (Pace forward) breathes
        // quickly (0.8 Hz corner), negative n (Pace laid back) slowly and heavily (0.05 Hz corner).
        // n runs -1.5 to +1.5 and does exactly nothing at 0.
        void setPaceInfluence(double n) noexcept { paceTarget = std::max(-1.5, std::min(1.5, n)); }

        // Test window: the breathing's change to the hiss level right now, in dB.
        double breathDbNow() const noexcept { return breathDb; }

        // Tests only: mute the hiss so ticks and pops can be measured on their own.
        void setHissEnabled(bool on) noexcept { hissEnabled = on; }

        // Adds dust to the signal. The signal also decides whether dust may play.
        void processStereo(float& left, float& right) noexcept
        {
            if (counter == 0)
            {
                controlStep();
                counter = dustControlInterval;
            }

            --counter;

            // Does the signal give Dust a reason to play? Hold for 3 s after it stops.
            if (std::max(std::abs(left), std::abs(right)) > dustActivityThreshold)
                hold = holdSamples;

            if (hold > 0)
            {
                --hold;
                gate = std::min(1.0, gate + gateOpenStep);
            }
            else
            {
                gate = std::max(0.0, gate - gateCloseStep);
            }

            // Events: shared by both channels, each with its own place in the stereo image.
            if (PoissonEvents::step(rng, tickProbability))
                startTick();

            if (popProbability > 0.0 && PoissonEvents::step(rng, popProbability))
                startPop();

            double crackleL = 0.0, crackleR = 0.0;

            for (auto& t : ticks)
            {
                if (! t.active)
                    continue;

                const double v = t.amplitude * t.envelope * std::sin(t.phase);
                crackleL += v * t.gainL;
                crackleR += v * t.gainR;

                t.phase += t.step;
                t.envelope *= t.decay;

                if (t.envelope < 1.0e-3)
                    t.active = false;
            }

            for (auto& p : pops)
            {
                if (! p.active)
                    continue;

                const double v = p.amplitude * p.envelope * std::cos(p.phase);
                crackleL += v * p.gainL;
                crackleR += v * p.gainR;

                p.phase += p.step;
                p.envelope *= p.decay;

                if (p.envelope < 1.0e-3)
                    p.active = false;
            }

            // Hiss: independent on each side.
            const double hissL = hiss(0), hissR = hiss(1);

            const double amount = std::max(settings.openness, gate);

            if (amount > 0.0)
            {
                const double h = hissEnabled ? hissGain : 0.0;

                left += static_cast<float>(amount * (crackleL + h * hissL));
                right += static_cast<float>(amount * (crackleR + h * hissR));
            }
        }

        const DustSettings& currentSettings() const noexcept { return settings; }
        double gateAmount() const noexcept { return std::max(settings.openness, gate); }

    private:
        struct Tick
        {
            bool active = false;
            double amplitude = 0, envelope = 0, decay = 0, phase = 0, step = 0, gainL = 0, gainR = 0;
        };

        struct Pop
        {
            bool active = false;
            double amplitude = 0, envelope = 0, decay = 0, phase = 0, step = 0, gainL = 0, gainR = 0;
        };

        double hiss(size_t channel) noexcept
        {
            double x = rng.gaussian();

            hissLow[channel] += lowCoef * (x - hissLow[channel]);
            x -= hissLow[channel];
            hissHigh[channel] += highCoef * (x - hissHigh[channel]);

            return hissNorm * hissHigh[channel];
        }

        // A random place in the stereo image. The louder side is always 1.
        void randomPan(double& gainL, double& gainR) noexcept
        {
            const double angle = 1.5707963267948966 * rng.uniform();
            const double l = std::cos(angle), r = std::sin(angle);
            const double loudest = std::max(l, r);

            gainL = l / loudest;
            gainR = r / loudest;
        }

        // Typical size with a long tail: about 4 dB either way, never more than 3 times.
        double randomSize(double typical) noexcept
        {
            return typical * std::min(dustMaxAmplitudeRatio, std::exp(0.5 * rng.gaussian()));
        }

        void startTick() noexcept
        {
            Tick* slot = &ticks[0];

            for (auto& t : ticks)
            {
                if (! t.active)
                {
                    slot = &t;
                    break;
                }

                if (t.envelope < slot->envelope)
                    slot = &t;
            }

            // A short bright burst: a damped sine at 2 to 9 kHz that dies in 0.15 to 1.2 ms.
            const double seconds = 0.00015 * std::pow(8.0, rng.uniform());
            const double hz = std::min(0.45 * fs, 2000.0 * std::pow(4.5, rng.uniform()) * std::pow(2.0, 0.8 * influenceSmoothed));

            slot->active = true;
            slot->amplitude = randomSize(tickPeak) * (rng.uniform() < 0.5 ? -1.0 : 1.0);
            slot->envelope = 1.0;
            slot->decay = std::exp(-1.0 / (seconds * fs));
            slot->phase = 0.9;           // starts near the first peak of the sine
            slot->step = 6.283185307179586 * hz / fs;
            randomPan(slot->gainL, slot->gainR);
        }

        void startPop() noexcept
        {
            Pop* slot = &pops[0];

            for (auto& p : pops)
            {
                if (! p.active)
                {
                    slot = &p;
                    break;
                }

                if (p.envelope < slot->envelope)
                    slot = &p;
            }

            // A low thump: a damped cosine at 90 to 250 Hz that dies in 12 to 30 ms.
            const double seconds = 0.012 * std::pow(2.5, rng.uniform());
            const double hz = 90.0 * std::pow(2.8, rng.uniform());

            slot->active = true;
            slot->amplitude = randomSize(popPeak) * (rng.uniform() < 0.5 ? -1.0 : 1.0);
            slot->envelope = 1.0;
            slot->decay = std::exp(-1.0 / (seconds * fs));
            slot->phase = 0.0;
            slot->step = 6.283185307179586 * hz / fs;
            randomPan(slot->gainL, slot->gainR);
        }

        void updateDerived() noexcept
        {
            const double wander = dustHissWanderDb * wanderWalk.current() + breathDb;
            hissGain = std::pow(10.0, (settings.hissDb + wander) / 20.0);
            tickPeak = std::pow(10.0, settings.tickPeakDb / 20.0);
            popPeak = std::pow(10.0, settings.popPeakDb / 20.0);
            tickProbability = PoissonEvents::probability(settings.tickRate, 1.0 / fs);
            popProbability = PoissonEvents::probability(settings.popRate, 1.0 / fs);
        }

        void controlStep() noexcept
        {
            smoothedKnob += knobCoef * (targetKnob - smoothedKnob);
            influenceSmoothed += knobCoef * (influenceTarget - influenceSmoothed);
            paceSmoothed += knobCoef * (paceTarget - paceSmoothed);

            if (std::abs(paceSmoothed) > 1.0e-6)
            {
                paceWalk.setCornerHz(paceSmoothed > 0.0 ? 0.8 : 0.05, static_cast<double>(dustControlInterval) / fs);
                breathDb = softBound(dustBreathDbAtOne * std::abs(paceSmoothed) * paceWalk.step(paceRng), dustBreathCapDb);
            }
            else
            {
                breathDb = 0.0;
            }

            settings = dustMapping(smoothedKnob);
            wanderWalk.step(rng);
            updateDerived();
        }

        double fs = 48000.0;
        double knobCoef = 0.01;
        double lowCoef = 0.1, highCoef = 0.5, hissNorm = 1.0;
        long holdSamples = 144000;
        double gateOpenStep = 0.001, gateCloseStep = 0.0001;

        Rng rng;
        Rng paceRng;
        SmoothWalk paceWalk;
        double paceTarget = 0.0, paceSmoothed = 0.0, breathDb = 0.0;
        OrnsteinUhlenbeck wanderWalk;

        double targetKnob = 0.0;
        double smoothedKnob = 0.0;
        double influenceTarget = 0.0, influenceSmoothed = 0.0;
        int counter = 0;
        DustSettings settings = dustMapping(0.0);

        double gate = 0.0;
        long hold = 0;
        bool hissEnabled = true;

        double hissGain = 0.0, tickPeak = 0.0, popPeak = 0.0;
        double tickProbability = 0.0, popProbability = 0.0;

        std::array<double, 2> hissLow { 0.0, 0.0 }, hissHigh { 0.0, 0.0 };
        std::array<Tick, 8> ticks;
        std::array<Pop, 4> pops;
    };
}
