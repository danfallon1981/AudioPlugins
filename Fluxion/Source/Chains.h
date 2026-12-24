#pragma once

// Stage 2: ORBIT and COMPLEXITY. Five frequency chains, each a band-pass filter feeding its own stereo delay
// with its own feedback state. Orbit sets the central filter frequency (1000 Hz at 12 o'clock). The other
// chains follow at octave spacing. Complexity brings in the secondary chains and then the tertiary chains,
// narrows every band, and sets how the chain times relate to the Grid.
//
//   chain          octave from Orbit   right of centre   left of centre
//   tertiary high        +2            Grid / 4          Grid x 4
//   secondary high       +1            Grid / 2          Grid x 2
//   central               0            Grid              Grid
//   secondary low        -1            Grid x 2          Grid / 2
//   tertiary low         -2            Grid x 4          Grid / 4
//
// Stage 3 adds PRESENCE (left raises the central chain, right raises the secondary and tertiary chains),
// CHARACTER (left ping-pong, right analogue), WANDER (movement inside the feedback paths only) and DIFFUSE
// (softening and spreading of the repeats, inside every feedback path).
//
// The filters only split the signal by frequency. Nothing here detects pitch or shifts it.
// This file uses only the C++ standard library.

#include "Delay.h"
#include "Wander.h"

namespace fluxion
{
    constexpr int numChains = 5;

    // Chain order: central, secondary low, secondary high, tertiary low, tertiary high.
    constexpr int chainOctave[numChains] = { 0, -1, +1, -2, +2 };

    constexpr double orbitCentreHz = 1000.0;
    constexpr double bandQAtCentre = 0.3;           // broad, so the default delay keeps its full range
    constexpr double bandQAtEnds = 4.0;
    constexpr double secondaryLevelDb = -4.0;
    constexpr double tertiaryLevelDb = -8.0;
    constexpr double qMakeupExponent = 0.2;         // narrow bands carry less energy: a gentle lift

    //==========================================================================
    // Mappings

    // Orbit knob 0 to 1 to the central frequency: 250 Hz, 1000 Hz at 12 o'clock, 4000 Hz. Logarithmic.
    inline double orbitHz(double knob) noexcept
    {
        const double p = 2.0 * std::min(1.0, std::max(0.0, knob)) - 1.0;
        return orbitCentreHz * std::pow(4.0, p);
    }

    // Distance from 12 o'clock, 0 to 1.
    inline double complexityDistance(double knob) noexcept
    {
        return std::min(1.0, std::abs(2.0 * std::min(1.0, std::max(0.0, knob)) - 1.0));
    }

    inline double smoothstep(double x) noexcept
    {
        const double t = std::min(1.0, std::max(0.0, x));
        return t * t * (3.0 - 2.0 * t);
    }

    // Linear gain of a chain for a Complexity distance c. Central is always 1. The secondary chains fade in
    // over the first half of the travel, the tertiary chains over the second half.
    inline double chainLevel(int chain, double c) noexcept
    {
        const int tier = std::abs(chainOctave[chain]);

        if (tier == 0)
            return 1.0;

        if (tier == 1)
            return smoothstep(c / 0.5) * std::pow(10.0, secondaryLevelDb / 20.0);

        return smoothstep((c - 0.5) / 0.5) * std::pow(10.0, tertiaryLevelDb / 20.0);
    }

    // Band selectivity: 0.3 at 12 o'clock, 4.0 at the ends, geometric in between.
    inline double bandQ(double c) noexcept
    {
        return bandQAtCentre * std::pow(bandQAtEnds / bandQAtCentre, std::min(1.0, std::max(0.0, c)));
    }

    // Narrow bands pass less of a broadband signal, so the output is lifted a little as Q rises.
    inline double qMakeup(double q) noexcept
    {
        return std::pow(q / bandQAtCentre, qMakeupExponent);
    }

    // Centre frequency of a chain, kept clear of Nyquist.
    inline double chainHz(int chain, double orbit, double sampleRate) noexcept
    {
        const double hz = orbit * std::pow(2.0, chainOctave[chain]);
        return std::min(hz, sampleRate * 0.45);
    }

    // Time of a chain relative to the Grid time. side is +1 right of centre, -1 left.
    inline double chainTimeRatio(int chain, int side) noexcept
    {
        return std::pow(2.0, -side * chainOctave[chain]);
    }

    inline double chainDelayMs(int chain, double baseMs, int side) noexcept
    {
        return foldDelayMs(baseMs * chainTimeRatio(chain, side));
    }

    // PRESENCE. Knob 0 to 1, 12 o'clock is balanced. Left of centre the central chain rises and the added
    // chains fall: +3 dB and -9 dB at the left end. Right of centre the added chains rise and the central
    // chain falls: +6 dB and -3 dB at the right end. Linear in dB with distance from centre.
    struct PresenceGains { double central; double added; };

    inline PresenceGains presenceGains(double knob) noexcept
    {
        const double p = 2.0 * std::min(1.0, std::max(0.0, knob)) - 1.0;
        const double d = std::abs(p);

        const double centralDb = p < 0.0 ? 3.0 * d : -3.0 * d;
        const double addedDb = p < 0.0 ? -9.0 * d : 6.0 * d;

        return { std::pow(10.0, centralDb / 20.0), std::pow(10.0, addedDb / 20.0) };
    }

    // CHARACTER. Knob 0 to 1, 12 o'clock is clean. Left of centre is ping-pong: the share of feedback that
    // crosses to the other side rises to 1 at the left end. Right of centre is analogue: the loop low-pass
    // falls from 8 kHz to 4.5 kHz, and an asymmetric saturation comes in (drive up to 2.5, asymmetry up to 0.15).
    struct CharacterParams { double cross; double lowPassHz; double drive; double asymmetry; };

    constexpr double loopLowPassHz = 8000.0;
    constexpr double analogueLowPassHz = 4500.0;
    constexpr double analogueDrive = 2.5;
    constexpr double analogueAsymmetry = 0.15;

    // position is the knob as -1 (left end) to +1 (right end).
    inline CharacterParams characterParams(double position) noexcept
    {
        const double p = std::min(1.0, std::max(-1.0, position));
        CharacterParams c { 0.0, loopLowPassHz, 0.0, 0.0 };

        if (p < 0.0)
        {
            c.cross = -p;
        }
        else if (p > 0.0)
        {
            c.lowPassHz = loopLowPassHz * std::pow(analogueLowPassHz / loopLowPassHz, p);
            c.drive = analogueDrive * p;
            c.asymmetry = analogueAsymmetry * p;
        }

        return c;
    }

    //==========================================================================
    // Band-pass with unit gain at its centre. Zavalishin's state variable filter: stable under fast changes.
    struct BandPass
    {
        double ic1[2] { 0.0, 0.0 };
        double ic2[2] { 0.0, 0.0 };
        double a1 = 0.0, a2 = 0.0, a3 = 0.0, k = 1.0;

        void set(double hz, double q, double sampleRate) noexcept
        {
            const double g = std::tan(3.14159265358979323846 * std::min(hz, sampleRate * 0.45) / sampleRate);
            k = 1.0 / q;
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        void reset() noexcept
        {
            ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0;
        }

        float process(int channel, float input) noexcept
        {
            const double v3 = static_cast<double>(input) - ic2[channel];
            const double v1 = a1 * ic1[channel] + a2 * v3;
            const double v2 = ic2[channel] + a2 * ic1[channel] + a3 * v3;

            ic1[channel] = 2.0 * v1 - ic1[channel];
            ic2[channel] = 2.0 * v2 - ic2[channel];

            return static_cast<float>(k * v1);
        }
    };

    // One-pole smoother for control values.
    struct Smoother
    {
        double value = 0.0;
        double alpha = 0.01;

        void prepare(double seconds, double controlRate) noexcept
        {
            alpha = 1.0 - std::exp(-1.0 / (seconds * controlRate));
        }

        void snap(double v) noexcept { value = v; }

        double next(double target) noexcept
        {
            value += alpha * (target - value);

            // Close enough lands exactly, so a control at rest is exactly its target.
            if (std::abs(target - value) < 1.0e-9)
                value = target;

            return value;
        }
    };

    //==========================================================================
    class ChainBank
    {
    public:
        static constexpr int controlInterval = 16;      // samples between filter updates

        void prepare(double newSampleRate)
        {
            sampleRate = newSampleRate;

            for (auto& delay : delays)
                delay.prepare(sampleRate);

            const double controlRate = sampleRate / controlInterval;

            logHz.prepare(0.04, controlRate);
            logQ.prepare(0.04, controlRate);
            characterPosition.prepare(0.04, controlRate);
            wanderPosition.prepare(0.1, controlRate);
            diffusePosition.prepare(0.04, controlRate);

            for (auto& wander : wanders)
                wander.prepare(static_cast<double>(controlInterval) / sampleRate);

            for (auto& s : level)
                s.prepare(0.03, controlRate);

            reseed(1);      // until the plugin gives it the instance's seed
            reset();
        }

        void reset()
        {
            for (auto& delay : delays)
                delay.reset();

            for (auto& band : bands)
                band.reset();

            for (auto& wander : wanders)
                wander.reset();

            counter = 0;
            controlsSnapped = false;
            wanderSnapped = false;
            diffuseSnapped = false;
        }

        // Where the controls are. Smoothed inside, so a knob move never steps.
        // orbit in Hz, c the Complexity distance 0 to 1, presenceKnob and characterKnob 0 to 1 (0.5 is centre).
        void setControls(double orbit, double c, double presenceKnob = 0.5, double characterKnob = 0.5) noexcept
        {
            orbitTarget = orbit;
            distanceTarget = c;
            presenceTarget = presenceGains(presenceKnob);
            characterTarget = 2.0 * std::min(1.0, std::max(0.0, characterKnob)) - 1.0;

            if (! controlsSnapped)
            {
                logHz.snap(std::log2(orbit));
                logQ.snap(std::log2(bandQ(c)));
                characterPosition.snap(characterTarget);

                for (int chain = 0; chain < numChains; ++chain)
                    level[chain].snap(levelTarget(chain));

                updateFilters();
                updateCharacter();
                controlsSnapped = true;
            }
        }

        // WANDER, knob 0 to 1. Smoothed inside. Timing movement is exactly zero at 12 o'clock.
        void setWander(double knob) noexcept
        {
            wanderTarget = 2.0 * std::min(1.0, std::max(0.0, knob)) - 1.0;

            if (! wanderSnapped)
            {
                wanderPosition.snap(wanderTarget);
                wanderSnapped = true;
            }
        }

        // DIFFUSE, knob 0 to 1. Smoothed inside.
        void setDiffuse(double knob) noexcept
        {
            diffuseTarget = 2.0 * std::min(1.0, std::max(0.0, knob)) - 1.0;

            if (! diffuseSnapped)
            {
                diffusePosition.snap(diffuseTarget);
                diffuseSnapped = true;
            }
        }

        // Every chain gets its own random streams from the plugin's seed.
        void reseed(std::uint64_t seed) noexcept
        {
            for (int chain = 0; chain < numChains; ++chain)
                wanders[chain].reseed(seed * std::uint64_t { 0x9E3779B97F4A7C15 } + static_cast<std::uint64_t>(chain + 1) * std::uint64_t { 0xBF58476D1CE4E5B9 });
        }

        // Times for all five chains from the Grid time. stepChange crossfades, otherwise they glide.
        void setTiming(double baseMs, int side, bool stepChange) noexcept
        {
            for (int chain = 0; chain < numChains; ++chain)
                delays[chain].setTarget(chainDelayMs(chain, baseMs, side) * 0.001 * sampleRate, stepChange);
        }

        void process(float inLeft, float inRight, float feedbackGain, float& wetLeft, float& wetRight) noexcept
        {
            if (counter == 0)
            {
                logHz.next(std::log2(orbitTarget));
                logQ.next(std::log2(bandQ(distanceTarget)));
                characterPosition.next(characterTarget);
                wanderPosition.next(wanderTarget);
                diffusePosition.next(diffuseTarget);

                for (int chain = 0; chain < numChains; ++chain)
                    level[chain].next(levelTarget(chain));

                updateFilters();
                updateCharacter();
            }

            counter = (counter + 1) % controlInterval;

            float sumLeft = 0.0f, sumRight = 0.0f;

            for (int chain = 0; chain < numChains; ++chain)
            {
                const float bandLeft = bands[chain].process(0, inLeft);
                const float bandRight = bands[chain].process(1, inRight);

                float wl, wr;
                delays[chain].process(bandLeft, bandRight, feedbackGain, wl, wr);

                const float gain = static_cast<float>(level[chain].value * makeup);

                sumLeft += wl * gain;
                sumRight += wr * gain;
            }

            wetLeft = sumLeft;
            wetRight = sumRight;
        }

        // For the tests.
        const StereoDelay& delay(int chain) const noexcept { return delays[chain]; }
        double currentLevel(int chain) const noexcept { return level[chain].value; }
        double currentQ() const noexcept { return std::pow(2.0, logQ.value); }
        double currentOrbitHz() const noexcept { return std::pow(2.0, logHz.value); }
        double currentCharacter() const noexcept { return characterPosition.value; }

    private:
        // Complexity sets how much of a chain is there. Presence then weights the central chain against the others.
        double levelTarget(int chain) const noexcept
        {
            const double presence = chainOctave[chain] == 0 ? presenceTarget.central : presenceTarget.added;
            return chainLevel(chain, distanceTarget) * presence;
        }

        // Every control step, each chain gets its character and its WANDER movement.
        void updateCharacter() noexcept
        {
            const CharacterParams params = characterParams(characterPosition.value);
            const WanderDepths depths = wanderDepths(wanderPosition.value);

            for (int chain = 0; chain < numChains; ++chain)
            {
                const WanderOutput move = wanders[chain].next(depths);

                // The low-pass wanders around its Character setting. Balance only ever turns one side down,
                // so the feedback gain never rises above what ENERGY set.
                const double lowPass = params.lowPassHz * std::pow(2.0, move.lowPassOctaves);
                const float leftGain = static_cast<float>(std::pow(10.0, std::min(0.0, move.balanceDb) / 20.0));
                const float rightGain = static_cast<float>(std::pow(10.0, std::min(0.0, -move.balanceDb) / 20.0));

                delays[chain].setCharacter(params.cross, lowPass, params.drive, params.asymmetry);
                delays[chain].setBalance(leftGain, rightGain);
                delays[chain].setDiffuse(diffusePosition.value);
                delays[chain].setModulation(move.offsetLeftSeconds * sampleRate, move.offsetRightSeconds * sampleRate, controlInterval);
            }
        }

        void updateFilters() noexcept
        {
            const double orbit = std::pow(2.0, logHz.value);
            const double q = std::pow(2.0, logQ.value);

            makeup = qMakeup(q);

            for (int chain = 0; chain < numChains; ++chain)
                bands[chain].set(chainHz(chain, orbit, sampleRate), q, sampleRate);
        }

        StereoDelay delays[numChains];
        BandPass bands[numChains];
        ChainWander wanders[numChains];
        Smoother logHz, logQ, characterPosition, wanderPosition, diffusePosition, level[numChains];

        double sampleRate = 48000.0;
        double orbitTarget = orbitCentreHz;
        double distanceTarget = 0.0;
        PresenceGains presenceTarget { 1.0, 1.0 };
        double characterTarget = 0.0;
        double wanderTarget = 0.0;
        bool wanderSnapped = false;
        double diffuseTarget = 0.0;
        bool diffuseSnapped = false;
        double makeup = 1.0;
        int counter = 0;
        bool controlsSnapped = false;
    };
}
