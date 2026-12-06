#pragma once

// HEAT: how harmonic energy behaves.
//
// One knob, two different states either side of Simmer at 12 o'clock.
//
//   Fracture (left)      breaks harmonic structure apart: three bands shaped on their
//                        own, with drive and asymmetry wandering on bounded random
//                        walks, and the harmonics' phases spread so they stop lining up.
//   Simmer (centre)      a rounded, asymmetric saturation.
//   Combustion (right)   builds harmonic structure up: more drive and a bank of
//                        Chebyshev harmonics (orders 2 to 7) added to the shaper.
//
// Everything runs at 4x the sample rate. Every extra stage is skipped exactly at 12
// o'clock, so Simmer is bit for bit what it was before these sides existed.
//
// The shaper is the one Age uses, with a higher drive and more asymmetry:
//     tanh(drive x (x + asymmetry x^2)) / drive
// For small signals it is x + asymmetry x^2 - drive^2 x^3 / 3, so a sine of
// amplitude A gets a second harmonic of asymmetry x A / 2 and a third of
// drive^2 x A^2 / 12, and small signals keep unity gain. tanh bends it over
// at high levels.
//
// Asymmetry makes DC, so a 5 Hz DC blocker follows it.
//
// Fracture's random movement uses the shared OrganicMod walks and one seed. Both
// channels share the same movement, so the stereo image holds and a mono input
// stays exactly mono. Nothing else in this module uses random numbers.
//
// Four influence hooks reach Heat from Mass and Pressure (Influence.h). Each is off, and then
// bit for bit invisible, at strength 0:
//   hook 5  (Erosion)    the top is lifted before the shaper (+6 dB above 3 kHz), so Heat turns brittle
//   hook 6  (Compaction) the shaper's asymmetry rises by 0.1 and a low-pass falls towards 6 kHz after
//                        it, so the harmonics are thick and darker
//   hook 9  (Implosion)  the drive follows the input level inversely, so the density of the
//                        saturation stays constant as the dynamics collapse (level matched)
//   hook 10 (Rupture)    the drive rises by up to 4 dB on transients, so harmonics sharpen on attacks
//
// This file uses only the C++ standard library.

#include "Crossover.h"
#include "OrganicMod.h"
#include "Oversampler.h"
#include "Pressure.h"
#include "Travel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace caldera
{
    struct HeatSettings
    {
        double drive = 3.06;
        double asymmetry = 0.355;
    };

    // The Simmer sound. Tuned, with Pressure in front of it, to the targets in the
    // reference: 2.0% second and 1.2% third harmonic for a 1 kHz sine at -18 dBFS in.
    inline HeatSettings heatSimmer() noexcept { return HeatSettings {}; }

    inline double heatShape(double x, double drive, double asymmetry) noexcept
    {
        // x + asymmetry x^2 turns back on itself below -1 / (2 asymmetry), so the input is
        // held there. Only the peaks of upsampled, heavily clipped signals ever reach it,
        // and it keeps the curve rising everywhere.
        x = std::max(x, -0.5 / asymmetry);

        return std::tanh(drive * (x + asymmetry * x * x)) / drive;
    }

    //==========================================================================
    // Everything the Heat knob controls.
    struct HeatControls
    {
        double drive = 3.06;             // Simmer's shaper, moving up in Combustion
        double asymmetry = 0.355;
        double bankLevel = 0.0;          // Chebyshev bank, amplitude of the second order (the rest follow)
        double fractureMix = 0.0;        // 0 Simmer's shaper only, 1 the three-band shaper only
        double jitterDepth = 0.0;        // most each band's drive wanders, in decades (1 is a factor of ten each way)
        double asymmetryWander = 0.0;    // most each band's asymmetry wanders, absolute
        double phaseSpread = 0.0;        // 0 off, 1 fully spread
        double preEmphasis = 0.0;        // Combustion lifts the top before the shaper: extra gain above 2.5 kHz, linear
    };

    // Strengths of the four hooks into Heat, 0 to 1.5. 1 is the designed size.
    struct HeatInfluences
    {
        double brittle = 0.0;    // hook 5, from Erosion
        double thick = 0.0;      // hook 6, from Compaction
        double level = 0.0;      // hook 9, from Implosion
        double attack = 0.0;     // hook 10, from Rupture

        bool any() const noexcept { return brittle > 0.0 || thick > 0.0 || level > 0.0 || attack > 0.0; }
    };

    // Sizes at strength 1.
    constexpr double heatBrittleDb = 6.0;            // lift above the corner
    constexpr double heatBrittleHz = 3000.0;
    constexpr double heatThickAsymmetry = 0.1;       // added to the shaper's asymmetry
    constexpr double heatThickHz = 6000.0;           // post-shaper low-pass corner
    constexpr double heatLevelRef = 0.1;             // the level (mean of |x|) at which hook 9 leaves the drive alone
    constexpr double heatLevelRange = 4.0;           // the drive moves by up to a factor of 4 either way (more past strength 1)
    constexpr double heatAttackDb = 4.0;             // most the drive rises on a transient

    // Fracture's drive per band: gentle on the lows so the weight holds, fierce on the top where fizz lives.
    constexpr double fractureDriveBand[3] = { 4.0, 14.0, 40.0 };
    constexpr double fractureAsymmetry = 0.20;
    constexpr double combustionDriveFar = 11.0;
    constexpr double combustionPreEmphasisHz = 2500.0;
    constexpr double fractureLowerHz = 300.0;
    constexpr double fractureUpperHz = 3000.0;
    constexpr double fracturePhaseHz = 1200.0;

    // knob is the panel position, 0 to 1, with 0.5 at 12 o'clock.
    inline HeatControls heatMapping(double knob) noexcept
    {
        HeatControls c;

        const double p = 2.0 * std::max(0.0, std::min(1.0, knob)) - 1.0;
        const double e = effectTravel(std::abs(p));    // 0 at 12 o'clock, 1 at 80% of turn, 1.30 at the end

        if (e <= 0.0)
            return c;

        if (p < 0.0)
        {
            // Fracture. The three-band shaper blends in over the first half of the travel.
            c.fractureMix = std::min(1.0, e / 0.5);
            c.jitterDepth = 1.0 * e;
            c.asymmetryWander = 0.25 * e;
            c.phaseSpread = std::min(1.0, e / 0.6);
        }
        else
        {
            // Combustion.
            c.drive = travelSize(3.06, combustionDriveFar, e);
            c.asymmetry = 0.355 + (0.30 - 0.355) * e;
            c.bankLevel = 0.5 * e;
            c.preEmphasis = 2.0 * e;
        }

        return c;
    }

    //==========================================================================
    class HeatEngine
    {
    public:
        void prepare(double sampleRate) noexcept
        {
            fs = sampleRate;
            dcCoef = std::exp(-6.283185307179586 * 5.0 / sampleRate);
            emphasisCoef = std::exp(-6.283185307179586 * combustionPreEmphasisHz / sampleRate);
            influenceCoef = 1.0 - std::exp(-1.0 / (0.050 * sampleRate));
            brittleCoef = std::exp(-6.283185307179586 * heatBrittleHz / sampleRate);
            thickCoef = std::exp(-6.283185307179586 * heatThickHz / sampleRate);
            levelAttackCoef = 1.0 - std::exp(-1.0 / (0.005 * sampleRate));
            levelReleaseCoef = 1.0 - std::exp(-1.0 / (0.080 * sampleRate));
            fastAttackCoef = 1.0 - std::exp(-1.0 / (0.0005 * sampleRate));
            fastReleaseCoef = 1.0 - std::exp(-1.0 / (0.020 * sampleRate));
            slowAttackCoef = 1.0 - std::exp(-1.0 / (0.025 * sampleRate));
            slowReleaseCoef = 1.0 - std::exp(-1.0 / (0.100 * sampleRate));
            boostCoef = 1.0 - std::exp(-1.0 / (0.003 * sampleRate));
            powerCoef = 1.0 - std::exp(-1.0 / (0.250 * sampleRate));

            const double t = std::tan(3.14159265358979323846 * fracturePhaseHz / fs);
            phaseCoef = (t - 1.0) / (t + 1.0);

            prepareCrossovers();
            setSeed(seed);
        }

        void reset() noexcept
        {
            for (auto& o : oversampler)
                o.reset();

            for (auto& c : crossover)
                c.reset();

            dcX1 = { 0.0, 0.0 };
            dcY1 = { 0.0, 0.0 };
            emphasisState = { 0.0, 0.0 };
            influence = {};
            brittleState = thickState = levelEnv = fastEnv = slowEnv = boostAmount = refPower = hookPower = { 0.0, 0.0 };
            lastHookGainDb = { 0.0, 0.0 };

            for (auto& s : phaseState)
                s = {};

            reseedWalks();
        }

        void setSettings(const HeatSettings& s) noexcept
        {
            controls.drive = s.drive;
            controls.asymmetry = s.asymmetry;
        }

        void setControls(const HeatControls& c) noexcept { controls = c; }

        // The hook strengths, as worked out from the knobs. Smoothed here over 50 ms.
        void setInfluences(const HeatInfluences& target) noexcept { influenceTarget = target; }
        const HeatInfluences& smoothedInfluences() const noexcept { return influence; }

        // For the tests: the gain hooks 9 and 10 put on the shaper's input, in dB, for the last sample.
        double hookGainDb(size_t channel) const noexcept { return lastHookGainDb[channel]; }

        // Tests only: turn the 4x oversampling off to hear what it prevents.
        void setOversampling(bool on) noexcept
        {
            oversampling = on;
            prepareCrossovers();
        }

        // Fracture's random movement starts from this seed.
        void setSeed(std::uint64_t newSeed) noexcept
        {
            seed = newSeed;
            reseedWalks();
        }

        // Call once per sample, before processing the channels. Only Fracture needs it:
        // every 32 samples the random walks take a step, and between steps their values glide.
        void beginSample() noexcept
        {
            smoothInfluences();

            if (controls.fractureMix <= 0.0)
                return;

            if (controlCounter == 0)
            {
                for (size_t i = 0; i < walks.size(); ++i)
                {
                    walkCurrent[i] = walkTarget[i];
                    walkTarget[i] = walks[i].step(rng);
                    walkStep[i] = (walkTarget[i] - walkCurrent[i]) / 32.0;
                }
            }

            for (size_t i = 0; i < walks.size(); ++i)
                walkCurrent[i] += walkStep[i];

            controlCounter = (controlCounter + 1) & 31;
        }

        double process(size_t channel, double x) noexcept
        {
            return process(channel, x, PressureShaper {});
        }

        // The same, with Pressure's clipper and folder in front of the shaper, inside the
        // oversampled loop. With a shaper that is not active and Simmer's controls this is
        // exactly the plain path.
        double process(size_t channel, double x, const PressureShaper& pre) noexcept
        {
            const bool shaped = pre.active();
            double y;

            // Combustion lifts the top before the shaper, so the highs saturate harder and the sound brightens.
            if (controls.preEmphasis > 0.0)
            {
                const double lp = (1.0 - emphasisCoef) * x + emphasisCoef * emphasisState[channel];
                emphasisState[channel] = lp;
                x += controls.preEmphasis * (x - lp);
            }

            // Hook 5 (Erosion): the top is lifted before the shaper, as a first-order shelf at 3 kHz.
            if (influence.brittle > 0.0)
            {
                const double lp = (1.0 - brittleCoef) * x + brittleCoef * brittleState[channel];
                brittleState[channel] = lp;
                x += (std::pow(10.0, heatBrittleDb * influence.brittle / 20.0) - 1.0) * (x - lp);
            }

            // Hooks 9 (Implosion) and 10 (Rupture) put a gain on the shaper's input and take it off again after,
            // so only the drive changes, not the level.
            const double g = (influence.level > 0.0 || influence.attack > 0.0) ? hookGain(channel, x) : 1.0;
            lastHookGainDb[channel] = g == 1.0 ? 0.0 : 20.0 * std::log10(g);

            if (oversampling)
            {
                std::array<double, 4> v;
                oversampler[channel].up(x, v);

                if (g == 1.0)
                {
                    for (auto& s : v)
                        s = shapeOne(channel, shaped ? pre(s) : s);

                    y = oversampler[channel].down(v);
                }
                else
                {
                    // The gain changes how hard the shaper is driven, and with it the loudness. Hooks 9 and 10 are
                    // level matched: the stage's output with and without the gain is averaged over about 250 ms,
                    // and the ratio holds the level where the plain stage would put it.
                    double refSum = 0.0, hookSum = 0.0;

                    for (auto& s : v)
                    {
                        double plain;
                        s = shapeOne(channel, shaped ? pre(s) : s, g, &plain);
                        refSum += plain * plain;
                        hookSum += s * s;
                    }

                    refPower[channel] += (0.25 * refSum - refPower[channel]) * powerCoef;
                    hookPower[channel] += (0.25 * hookSum - hookPower[channel]) * powerCoef;

                    y = oversampler[channel].down(v);

                    if (hookPower[channel] > 1.0e-14 && refPower[channel] > 1.0e-14)
                        y *= std::max(0.5, std::min(2.0, std::sqrt(refPower[channel] / hookPower[channel])));
                }
            }
            else
            {
                y = shapeOne(channel, shaped ? pre(x) : x, g);
            }

            // Hook 6 (Compaction): a low-pass after the shaper, blended in by min(1, strength), so the harmonics darken.
            if (influence.thick > 0.0)
            {
                const double lp = (1.0 - thickCoef) * y + thickCoef * thickState[channel];
                thickState[channel] = lp;
                y += std::min(1.0, influence.thick) * (lp - y);
            }

            // Fracture spreads the phase of the harmonics with two first-order allpass filters.
            if (controls.phaseSpread > 0.0)
            {
                auto& st = phaseState[channel];
                double a = y;

                for (int i = 0; i < 2; ++i)
                {
                    const double out = phaseCoef * a + st[static_cast<size_t>(i)].x1 - phaseCoef * st[static_cast<size_t>(i)].y1;
                    st[static_cast<size_t>(i)].x1 = a;
                    st[static_cast<size_t>(i)].y1 = out;
                    a = out;
                }

                y += controls.phaseSpread * (a - y);
            }

            // 5 Hz DC blocker.
            const double out = y - dcX1[channel] + dcCoef * dcY1[channel];
            dcX1[channel] = y;
            dcY1[channel] = out;
            return out;
        }

    private:
        // One sample through Heat's nonlinear stage, at whatever rate the loop runs. With a gain g (hooks 9 and 10)
        // the stage is driven by g x s and the result is divided by g again. If plain is given it also receives what
        // the stage would have produced with g = 1, from the same band split, so the two can be level matched.
        // With g = 1 and no plain this is exactly the stage as it was before the hooks.
        double shapeOne(size_t channel, double s, double g = 1.0, double* plain = nullptr) noexcept
        {
            const double asymmetryNow = controls.asymmetry + heatThickAsymmetry * influence.thick;
            double out = heatShape(g * s, controls.drive, asymmetryNow) / g;
            double outPlain = 0.0;

            if (plain != nullptr)
                outPlain = heatShape(s, controls.drive, asymmetryNow);

            if (controls.fractureMix > 0.0)
            {
                double lo, mid, hi;
                crossover[channel].process(s, lo, mid, hi);

                const double bands[3] = { lo, mid, hi };
                double fractured = 0.0, fracturedPlain = 0.0;

                for (size_t b = 0; b < 3; ++b)
                {
                    const double drive = fractureDriveBand[b] * std::pow(10.0, controls.jitterDepth * walkCurrent[b]);
                    const double asym = std::max(0.0, std::min(0.5, fractureAsymmetry + controls.asymmetryWander * walkCurrent[3 + b]));
                    fractured += heatShape(g * bands[b], drive, asym) / g;

                    if (plain != nullptr)
                        fracturedPlain += heatShape(bands[b], drive, asym);
                }

                out += controls.fractureMix * (fractured - out);

                if (plain != nullptr)
                    outPlain += controls.fractureMix * (fracturedPlain - outPlain);
            }

            if (controls.bankLevel > 0.0)
            {
                out += controls.bankLevel * bankOf(out) / controls.drive;

                if (plain != nullptr)
                    outPlain += controls.bankLevel * bankOf(outPlain) / controls.drive;
            }

            if (plain != nullptr)
                *plain = outPlain;

            return out;
        }

        // Chebyshev polynomials T2 to T7 of the shaper's own saturated output, u = out x drive,
        // which stays between -1 and 1. T_k(u) - T_k(0) is zero at zero, so silence stays
        // silence. Orders weigh 1 / (k / 2)^2, so no single order dominates, and the bank
        // is scaled by 1 / drive (by the caller) to sit at the same level as the shaper's output.
        double bankOf(double out) const noexcept
        {
            const double u = std::max(-1.0, std::min(1.0, out * controls.drive));
            double t0 = 1.0, t1 = u, bank = 0.0;
            double z0 = 1.0, z1 = 0.0;

            for (int k = 2; k <= 7; ++k)
            {
                const double t2 = 2.0 * u * t1 - t0;
                const double z2 = -z0;                         // T_k(0) from T_{k-2}(0)
                const double w = 4.0 / (static_cast<double>(k) * static_cast<double>(k));
                bank += w * (t2 - z2);
                t0 = t1; t1 = t2;
                z0 = z1; z1 = z2;
            }

            return bank;
        }

        // The gain hooks 9 and 10 put on the shaper's input. Both read the input before the shaper.
        double hookGain(size_t channel, double x) noexcept
        {
            const double a = std::abs(x);
            double gain = 1.0;

            if (influence.level > 0.0)
            {
                // Hook 9: drive follows the level inversely, g = (ref / level)^min(1, strength), limited to a factor of 4
                // either way (wider past strength 1).
                levelEnv[channel] += (a - levelEnv[channel]) * (a > levelEnv[channel] ? levelAttackCoef : levelReleaseCoef);
                const double range = std::pow(heatLevelRange, std::max(1.0, influence.level));
                const double ratio = heatLevelRef / std::max(levelEnv[channel], 1.0e-6);
                gain *= std::max(1.0 / range, std::min(range, std::pow(ratio, std::min(1.0, influence.level))));
            }

            if (influence.attack > 0.0)
            {
                // Hook 10: a fast follower against a slow one. A ratio above 1.25 (a deadband, so a steady tone is left
                // alone) opens a boost of up to 4 dB x strength, smoothed over about 3 ms.
                fastEnv[channel] += (a - fastEnv[channel]) * (a > fastEnv[channel] ? fastAttackCoef : fastReleaseCoef);
                slowEnv[channel] += (a - slowEnv[channel]) * (a > slowEnv[channel] ? slowAttackCoef : slowReleaseCoef);
                const double ratio = fastEnv[channel] / std::max(slowEnv[channel], 1.0e-6);
                const double u = std::max(0.0, std::min(1.0, (ratio - 1.25) / 1.5));
                const double target = u * u * (3.0 - 2.0 * u);
                boostAmount[channel] += (target - boostAmount[channel]) * boostCoef;
                gain *= std::pow(10.0, heatAttackDb * influence.attack * boostAmount[channel] / 20.0);
            }

            return gain;
        }

        void smoothInfluences() noexcept
        {
            if (! influence.any() && ! influenceTarget.any())
                return;

            const auto glide = [this](double& now, double target) noexcept
            {
                if (target == 0.0 && now < 1.0e-6)
                    now = 0.0;
                else
                    now += (target - now) * influenceCoef;
            };

            glide(influence.brittle, influenceTarget.brittle);
            glide(influence.thick, influenceTarget.thick);
            glide(influence.level, influenceTarget.level);
            glide(influence.attack, influenceTarget.attack);

            // A hook that has ended starts clean the next time.
            if (influence.brittle == 0.0) brittleState = { 0.0, 0.0 };
            if (influence.thick == 0.0) thickState = { 0.0, 0.0 };
            if (influence.level == 0.0) levelEnv = { 0.0, 0.0 };
            if (influence.level == 0.0 && influence.attack == 0.0) refPower = hookPower = { 0.0, 0.0 };

            if (influence.attack == 0.0)
            {
                fastEnv = slowEnv = boostAmount = { 0.0, 0.0 };
            }

            // The low-pass for hook 6 sits at 6 kHz up to strength 1 and falls to 4 kHz at 1.5.
            const double corner = heatThickHz / std::max(1.0, influence.thick);
            thickCoef = std::exp(-6.283185307179586 * corner / fs);
        }

        void prepareCrossovers() noexcept
        {
            const double rate = oversampling ? 4.0 * fs : fs;

            for (auto& c : crossover)
                c.prepare(rate, fractureLowerHz, fractureUpperHz);
        }

        void reseedWalks() noexcept
        {
            rng.reseed(seed);
            const double step = 32.0 / fs;
            const double driftCorner[3] = { 6.0, 25.0, 80.0 };

            for (size_t b = 0; b < 3; ++b)
            {
                walks[b].setup(driftCorner[b], step, 0.5, 1.0);        // drive movement
                walks[3 + b].setup(driftCorner[b] * 0.6, step, 0.5, 1.0);   // asymmetry movement
                walks[b].reset();
                walks[3 + b].reset();
            }

            walkCurrent.fill(0.0);
            walkTarget.fill(0.0);
            walkStep.fill(0.0);
            controlCounter = 0;
        }

        struct AllpassState { double x1 = 0.0, y1 = 0.0; };

        double fs = 48000.0;
        HeatControls controls;
        bool oversampling = true;
        double dcCoef = 0.9993;
        double phaseCoef = -0.9;
        double emphasisCoef = 0.7;
        std::array<double, 2> emphasisState { 0.0, 0.0 };

        // Influence hooks (Influence.h).
        HeatInfluences influence, influenceTarget;
        double influenceCoef = 0.0004, brittleCoef = 0.8, thickCoef = 0.5;
        double levelAttackCoef = 0.004, levelReleaseCoef = 0.0003;
        double fastAttackCoef = 0.04, fastReleaseCoef = 0.001, slowAttackCoef = 0.0008, slowReleaseCoef = 0.0002, boostCoef = 0.007;
        double powerCoef = 0.00008;
        std::array<double, 2> refPower { 0.0, 0.0 }, hookPower { 0.0, 0.0 };
        std::array<double, 2> brittleState { 0.0, 0.0 }, thickState { 0.0, 0.0 }, levelEnv { 0.0, 0.0 };
        std::array<double, 2> fastEnv { 0.0, 0.0 }, slowEnv { 0.0, 0.0 }, boostAmount { 0.0, 0.0 }, lastHookGainDb { 0.0, 0.0 };
        std::uint64_t seed = 1;
        Rng rng;
        std::array<BoundedWalk, 6> walks;
        std::array<double, 6> walkCurrent {}, walkTarget {}, walkStep {};
        int controlCounter = 0;
        std::array<Oversampler4, 2> oversampler;
        std::array<Crossover3, 2> crossover;
        std::array<std::array<AllpassState, 2>, 2> phaseState {};
        std::array<double, 2> dcX1 { 0.0, 0.0 }, dcY1 { 0.0, 0.0 };
    };
}
