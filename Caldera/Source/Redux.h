#pragma once

// VENT and REDUX: the destructive layer, and the control that lets it boil over.
//
// Vent is the centre knob of the triangle. It decides how much of Redux is heard and
// how deep it goes, and the three primaries (Heat, Mass, Pressure) decide how it sounds.
//
//   Redux gate     G = e(Vent)^2 x (0.7 + 0.3 x c), with c the mean of the three primaries'
//                  effects, limited to 1.5. Vent at 12 o'clock makes G exactly 0: no Redux
//                  and not one sample of the output changes. Vent alone off centre already
//                  gives some Redux, and every primary off centre adds more.
//   Depth          r = min(r_max, G / 1.5), bits b = 16 x (1/8)^r, so r = 1/3 is 8 bits,
//                  2/3 is 4 bits and 1 is 2 bits. r_max is 0.8 (about 3 bits) unless all
//                  three primaries are off centre, which is what full destruction needs.
//   Tap            Vent left feeds Redux from before Heat's shaper, so it receives raw,
//                  crushed signal. Vent right feeds it from after Heat, already dense.
//                  The tap crossfades through the middle.
//   Hot signal     the tap is lifted by (1 + G) and soft clipped before it is quantised.
//   Level          the branch is matched in level to the main path by a slow RMS comparison
//                  (about a quarter of a second), then scaled by G^2 up to G of 1, added to
//                  the main path, and the sum is divided by sqrt(1 + gain^2 + 2 gain rho), with
//                  rho the measured correlation of the branch with the main path, so loudness
//                  stays put however the primaries and Vent are set.
//
// The six states of the primaries shape what the quantiser sees:
//   Fracture      the quantiser's steps are uneven: its thresholds wander on a seeded walk
//   Combustion    pre-emphasis above 2 kHz, so the quantising noise is bright
//   Erosion       only the top (above 600 Hz) is quantised
//   Compaction    only the low and low-mid (below 600 Hz) are quantised
//   Implosion     the signal is compressed hard before it is quantised
//   Rupture       the signal is hard clipped before it is quantised
//
// There is no dither: silence in gives exactly silence out. Both channels share the same
// random walk, so a mono input stays exactly mono. This file uses only the C++ standard
// library.

#include "DspCommon.h"
#include "OrganicMod.h"
#include "Pressure.h"
#include "Travel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace caldera
{
    // What Vent alone gives, as a share of the full gate. 0.6 in the first build, 0.7 after Dan found Vent
    // alone a little too quiet (about 6.1 bits with the branch at -6 dB at 80% of turn).
    constexpr double reduxVentFloor = 0.7;

    struct ReduxControls
    {
        double gate = 0.0;           // G
        double bits = 16.0;
        double branchGain = 0.0;     // how much of the branch is added
        double tap = 0.5;            // 0 before Heat's shaper, 1 after
        double fracture = 0.0, combustion = 0.0, erosion = 0.0, compaction = 0.0, implosion = 0.0, rupture = 0.0;

        bool active() const noexcept { return gate > 0.0; }
    };

    // Knobs are panel positions, 0 to 1, 0.5 at 12 o'clock.
    inline ReduxControls ventMapping(double pressureKnob, double heatKnob, double massKnob, double ventKnob) noexcept
    {
        ReduxControls c;

        const auto position = [](double k) { return 2.0 * std::max(0.0, std::min(1.0, k)) - 1.0; };
        const double pP = position(pressureKnob), pH = position(heatKnob), pM = position(massKnob), pV = position(ventKnob);
        const double eP = effectTravel(std::abs(pP)), eH = effectTravel(std::abs(pH)), eM = effectTravel(std::abs(pM)), eV = effectTravel(std::abs(pV));

        if (eV <= 0.0)
            return c;

        const double mean = (eP + eH + eM) / 3.0;
        c.gate = std::min(1.5, eV * eV * (reduxVentFloor + (1.0 - reduxVentFloor) * mean));

        const double rMax = 0.8 + 0.2 * std::min(1.0, eP * eH * eM);
        const double r = std::min(rMax, c.gate / 1.5);

        c.bits = 16.0 * std::pow(1.0 / 8.0, r);
        c.branchGain = std::min(1.0, c.gate) * std::min(1.0, c.gate);
        c.tap = 0.5 + 0.5 * pV;

        const auto state = [](double p, double e, bool negative) { return (negative ? p < 0.0 : p > 0.0) ? std::min(1.0, e) : 0.0; };
        c.implosion = state(pP, eP, true);
        c.rupture = state(pP, eP, false);
        c.fracture = state(pH, eH, true);
        c.combustion = state(pH, eH, false);
        c.erosion = state(pM, eM, true);
        c.compaction = state(pM, eM, false);

        return c;
    }

    //==========================================================================
    class ReduxEngine
    {
    public:
        void prepare(double sampleRate) noexcept
        {
            fs = sampleRate;
            splitCoef = std::exp(-6.283185307179586 * 600.0 / fs);
            emphasisCoef = std::exp(-6.283185307179586 * 2000.0 / fs);

            PressureSettings s;
            s.thresholdDb = -20.0;
            s.ratio = 10.0;
            s.kneeDb = 6.0;
            s.attackSeconds = 0.001;
            s.releaseSeconds = 0.060;
            squash.prepare(fs);
            squash.setSettings(s);
            matchCoef = std::exp(-1.0 / (0.250 * fs));

            setSeed(seed);
            reset();
        }

        void reset() noexcept
        {
            squash.reset();
            mainPower = branchPower = crossPower = 0.0;
            splitState = emphasisState = { 0.0, 0.0 };
            walk.reset();
            stepWalk.reset();
            rng.reseed(seed ^ 0x2545f491u);
        }

        // The factor that holds the level of main + gain x branch where the main path's level was,
        // from the measured correlation of the two.
        double sumNormalisation(double gain) const noexcept
        {
            const double rho = (mainPower < 1.0e-12 || branchPower < 1.0e-12) ? 1.0
                             : std::max(-1.0, std::min(1.0, crossPower / std::sqrt(mainPower * branchPower)));
            return 1.0 / std::sqrt(std::max(0.05, 1.0 + gain * gain + 2.0 * gain * rho));
        }

        // Tests only.
        void setLevelMatch(bool on) noexcept { levelMatch = on; }

        void setSeed(std::uint64_t newSeed) noexcept
        {
            seed = newSeed;
            walk.setup(3000.0, 1.0 / fs, 0.5, 1.0);
            walk.reset();
            stepWalk.setup(1500.0, 1.0 / fs, 0.5, 1.0);
            stepWalk.reset();
            rng.reseed(seed ^ 0x2545f491u);
        }

        // Takes the tap and the main path for both channels and gives the branch, matched in level to the main path.
        void processStereo(float inL, float inR, float mainL, float mainR, const ReduxControls& c, float& outL, float& outR) noexcept
        {
            if (! c.active())
            {
                outL = outR = 0.0f;
                return;
            }

            const double hot = 1.0 + c.gate;
            double q = std::pow(2.0, 1.0 - c.bits);
            double v[2] = { softClip(static_cast<float>(inL * hot)), softClip(static_cast<float>(inR * hot)) };

            // Implosion: compressed hard before it is quantised.
            if (c.implosion > 0.0)
            {
                float l = static_cast<float>(v[0]), r = static_cast<float>(v[1]);
                squash.processStereo(l, r);
                v[0] += c.implosion * (static_cast<double>(l) - v[0]);
                v[1] += c.implosion * (static_cast<double>(r) - v[1]);
            }

            // Rupture: hard clipped before it is quantised.
            if (c.rupture > 0.0)
            {
                for (auto& s : v)
                {
                    const double hard = std::max(-0.5, std::min(0.5, s * (1.0 + 2.0 * c.rupture)));
                    s += c.rupture * (hard - s);
                }
            }

            // Combustion: pre-emphasis above 2 kHz.
            if (c.combustion > 0.0)
            {
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    const double lp = (1.0 - emphasisCoef) * v[ch] + emphasisCoef * emphasisState[ch];
                    emphasisState[ch] = lp;
                    v[ch] += 2.0 * c.combustion * (v[ch] - lp);
                }
            }

            // Fracture: the steps are uneven. The thresholds wander and the step size itself wanders by up to half.
            // The offset stays under half a step, so silence stays silent.
            double offset = 0.0;

            if (c.fracture > 0.0)
            {
                offset = 0.45 * c.fracture * walk.step(rng);
                q *= 1.0 + 0.5 * c.fracture * stepWalk.step(rng);
            }

            // Which parts are quantised: Erosion only the top, Compaction only the lows. With neither, the whole
            // signal goes through one quantiser, and the two band versions fade in with the state.
            const double lowWeight = c.compaction > 0.0 ? c.compaction : (c.erosion > 0.0 ? 1.0 - c.erosion : 1.0);
            const double highWeight = c.erosion > 0.0 ? c.erosion : (c.compaction > 0.0 ? 1.0 - c.compaction : 1.0);
            const double bandMix = std::max(c.erosion, c.compaction);

            double out[2];

            for (size_t ch = 0; ch < 2; ++ch)
            {
                double y = quantise(v[ch], q, offset);

                if (bandMix > 0.0)
                {
                    const double lp = (1.0 - splitCoef) * v[ch] + splitCoef * splitState[ch];
                    splitState[ch] = lp;
                    const double hp = v[ch] - lp;
                    const double banded = lp + lowWeight * (quantise(lp, q, offset) - lp) + hp + highWeight * (quantise(hp, q, offset) - hp);
                    y += bandMix * (banded - y);
                }

                out[ch] = y;
            }

            // Level: a slow comparison of the branch's power with the main path's.
            mainPower += (0.5 * (static_cast<double>(mainL) * mainL + static_cast<double>(mainR) * mainR) - mainPower) * (1.0 - matchCoef);
            branchPower += (0.5 * (out[0] * out[0] + out[1] * out[1]) - branchPower) * (1.0 - matchCoef);
            crossPower += (0.5 * (out[0] * static_cast<double>(mainL) + out[1] * static_cast<double>(mainR)) - crossPower) * (1.0 - matchCoef);
            const double match = (! levelMatch || branchPower < 1.0e-12) ? 1.0 : std::max(0.03, std::min(8.0, std::sqrt(mainPower / branchPower)));

            outL = static_cast<float>(out[0] * match);
            outR = static_cast<float>(out[1] * match);
        }

    private:
        static double quantise(double v, double q, double offset) noexcept
        {
            return q * std::floor(v / q + 0.5 + offset);
        }

        double fs = 48000.0;
        double splitCoef = 0.92, emphasisCoef = 0.77, matchCoef = 0.9999;
        double mainPower = 0.0, branchPower = 0.0, crossPower = 0.0;
        bool levelMatch = true;
        std::array<double, 2> splitState { 0.0, 0.0 }, emphasisState { 0.0, 0.0 };
        PressureEngine squash;
        std::uint64_t seed = 1;
        Rng rng;
        BoundedWalk walk, stepWalk;
    };
}
