#pragma once

// PRESSURE: how the signal responds to force.
//
// One knob, two different states either side of Simmer at 12 o'clock.
//
//   Implosion (left)   crushes the signal inward: the threshold falls, the ratio
//                      climbs to 12 to 1, attack and release shorten, and from
//                      40% of turn a wavefolder folds the signal back on itself
//                      (to 0.25 of full scale at 80% of turn).
//   Simmer (centre)    gentle drive and soft compression.
//   Rupture (right)    forces the signal outward: pre-drive climbs to +18 dB, the
//                      compressor relaxes towards 1 to 1 with a slower attack so
//                      transients pass (and gain up to 3 dB), and a clipper moves
//                      from a soft knee to a hard asymmetric clip.
//
// Everything is a function of the knob position, never of the audio, and every
// extra stage is skipped exactly at 12 o'clock, so Simmer is bit for bit what it
// was before these sides existed.
//
// The compressor has one linked detector for both channels, so the stereo image
// never shifts, and no lookahead, so it adds no latency. The clipper and the
// folder are sample-by-sample shapers that run inside Heat's 4x oversampled loop.
//
// Silence in gives exactly silence out. Only influence hook 3 uses random numbers, on its own stream.
//
// Four influence hooks reach Pressure from Heat and Mass (Influence.h). Each is off, and then
// bit for bit invisible, at strength 0:
//   hook 3  (Fracture)    the compressor threshold and the clip level wander by up to 3 dB on
//                         bounded random walks, so the clipping is uneven
//   hook 4  (Combustion)  the knees harden, the release shortens by 30% and the negative clip level
//                         falls by 20%, so the clip is brighter and more lopsided
//   hook 7  (Erosion)     the detector hears through a 300 Hz high-pass, so the compressor reacts
//                         to the top and snaps
//   hook 8  (Compaction)  the detector hears the low band doubled and the release stretches 40%,
//                         so heavy lows pump the compressor
//
// This file uses only the C++ standard library.

#include "OrganicMod.h"
#include "Travel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace caldera
{
    struct PressureSettings
    {
        double thresholdDb = -10.0;
        double ratio = 1.5;
        double kneeDb = 12.0;
        double attackSeconds = 0.010;
        double releaseSeconds = 0.120;
    };

    inline PressureSettings pressureSimmer() noexcept { return PressureSettings {}; }

    // Gain reduction in dB (0 or negative) for a level in dB.
    inline double pressureGainReductionDb(const PressureSettings& s, double levelDb) noexcept
    {
        const double over = levelDb - s.thresholdDb;
        const double slope = 1.0 / s.ratio - 1.0;

        if (2.0 * over < -s.kneeDb)
            return 0.0;

        if (2.0 * std::abs(over) <= s.kneeDb)
        {
            const double t = over + 0.5 * s.kneeDb;
            return slope * t * t / (2.0 * s.kneeDb);
        }

        return slope * over;
    }

    //==========================================================================
    // The clipper and the folder. They act on one sample at a time and are meant to
    // run inside an oversampled loop. Both do nothing when their amount is 0 or
    // their level is 1, and active() says so.
    struct PressureShaper
    {
        double clipAmount = 0.0;     // 0 off, 1 fully clipped
        double clipKneeDb = 12.0;    // 12 soft, 0 hard
        double foldLevel = 1.0;      // 1 off, lower folds sooner
        double ceilingScale = 1.0;   // hook 3 moves both clip ceilings together
        double negativeScale = 1.0;  // hook 4 lowers the negative ceiling only

        static constexpr double clipCeilingPositive = 0.75;
        static constexpr double clipCeilingNegative = 0.60;

        bool active() const noexcept { return clipAmount > 0.0 || foldLevel < 1.0; }

        // Soft-knee clip of one polarity. Straight up to the knee, then a quadratic
        // that reaches the ceiling with no slope, then flat.
        static double clipOne(double t, double ceiling, double kneeDb) noexcept
        {
            const double a = ceiling * std::pow(10.0, -kneeDb / 20.0);
            const double w = 2.0 * (ceiling - a);

            if (t <= a)
                return t;

            if (w < 1.0e-9 || t >= a + w)
                return ceiling;

            return t - (t - a) * (t - a) / (2.0 * w);
        }

        double clip(double x) const noexcept
        {
            const double y = x >= 0.0 ? clipOne(x, clipCeilingPositive * ceilingScale, clipKneeDb)
                                      : -clipOne(-x, clipCeilingNegative * ceilingScale * negativeScale, clipKneeDb);

            return x + clipAmount * (y - x);
        }

        // Triangle fold: the signal reflects off +level and -level, however far it goes.
        static double fold(double x, double level) noexcept
        {
            const double y = x / level;
            double m = std::fmod(y + 1.0, 4.0);

            if (m < 0.0)
                m += 4.0;

            return level * (1.0 - std::abs(m - 2.0));
        }

        double operator()(double x) const noexcept
        {
            if (clipAmount > 0.0)
                x = clip(x);

            if (foldLevel < 1.0)
                x = fold(x, foldLevel);

            return x;
        }
    };

    //==========================================================================
    // Everything the Pressure knob controls.
    struct PressureControls
    {
        PressureSettings comp;
        double preMakeupDb = 0.0;        // level restored after the compressor, before the shapers
        double predriveDb = 0.0;
        double transientBoostDb = 0.0;   // most the transient emphasis can add
        PressureShaper shaper;
    };

    // Level in dBFS at which the compressor's lost level is put back. The detector
    // sits near here on pink noise at -18 dBFS RMS.
    constexpr double pressureReferenceLevelDb = -9.2;
    constexpr double pressureMaxPreMakeupDb = 30.0;

    // knob is the panel position, 0 to 1, with 0.5 at 12 o'clock.
    inline PressureControls pressureMapping(double knob) noexcept
    {
        PressureControls c;

        const double p = 2.0 * std::max(0.0, std::min(1.0, knob)) - 1.0;
        const double e = effectTravel(std::abs(p));    // 0 at 12 o'clock, 1 at 80% of turn, 1.30 at the end

        if (e <= 0.0)
            return c;

        if (p < 0.0)
        {
            // Implosion.
            c.comp.thresholdDb = std::max(-50.0, -10.0 - 26.0 * e);
            c.comp.ratio = travelSize(1.5, 12.0, e);
            c.comp.attackSeconds = std::max(0.0002, 0.010 * std::pow(0.05, e));
            c.comp.releaseSeconds = std::max(0.010, 0.120 * std::pow(1.0 / 3.0, e));

            // The folder engages from 40% of turn (effect travel 0.55) and runs to 0.25 at 80% of turn.
            // The reference table had 0.5, but the compressor holds typical program below 0.35 in
            // Implosion, so 0.5 never folded anything at normal levels.
            const double u = (e - effectTravel(0.4)) / (1.0 - effectTravel(0.4));
            c.shaper.foldLevel = u <= 0.0 ? 1.0 : std::max(0.10, 1.0 - 0.75 * u);
        }
        else
        {
            // Rupture.
            c.comp.ratio = std::max(1.0, 1.5 - 0.4 * e);
            c.comp.attackSeconds = 0.010 * std::pow(3.0, e);
            c.predriveDb = 18.0 * e;
            c.transientBoostDb = 3.0 * e;
            c.shaper.clipAmount = std::min(1.0, e / 0.5);
            c.shaper.clipKneeDb = 12.0 * (1.0 - std::min(1.0, e));
        }

        // Put back the level the compressor takes at the reference level, measured against
        // what Simmer takes, so 12 o'clock stays exactly as it was.
        const double simmerReduction = pressureGainReductionDb(pressureSimmer(), pressureReferenceLevelDb);
        const double reduction = pressureGainReductionDb(c.comp, pressureReferenceLevelDb);
        c.preMakeupDb = std::min(pressureMaxPreMakeupDb, simmerReduction - reduction);

        return c;
    }

    // Strengths of the four hooks into Pressure, 0 to 1.5. 1 is the designed size.
    struct PressureInfluences
    {
        double wander = 0.0;     // hook 3, from Fracture
        double harden = 0.0;     // hook 4, from Combustion
        double top = 0.0;        // hook 7, from Erosion
        double pump = 0.0;       // hook 8, from Compaction

        bool any() const noexcept { return wander > 0.0 || harden > 0.0 || top > 0.0 || pump > 0.0; }
    };

    // Sizes at strength 1.
    constexpr double pressureWanderDb = 3.0;         // threshold and clip level wander, each way
    constexpr double pressureHardenKnee = 0.6;       // share of the knee removed (never more than 90%)
    constexpr double pressureHardenRelease = 0.3;    // release shortens by this share
    constexpr double pressureHardenNegative = 0.2;   // the negative clip level falls by this share
    constexpr double pressureTopHz = 300.0;          // detector high-pass corner
    constexpr double pressureLowHz = 200.0;          // detector low band corner
    constexpr double pressurePumpRelease = 0.4;      // release stretches by this share

    //==========================================================================
    class PressureEngine
    {
    public:
        void prepare(double sampleRate) noexcept
        {
            fs = sampleRate;
            fastAttack = std::exp(-1.0 / (0.001 * fs));
            fastRelease = std::exp(-1.0 / (0.030 * fs));
            slowAttack = std::exp(-1.0 / (0.030 * fs));
            slowRelease = std::exp(-1.0 / (0.120 * fs));
            influenceCoef = 1.0 - std::exp(-1.0 / (0.050 * fs));
            topCoef = 1.0 - std::exp(-6.283185307179586 * pressureTopHz / fs);
            lowCoef = 1.0 - std::exp(-6.283185307179586 * pressureLowHz / fs);
            matchCoef = 1.0 - std::exp(-1.0 / (0.5 * fs));
            setControls(controls);
            reset();
        }

        void reset() noexcept
        {
            envelope = 0.0;
            reductionDb = 0.0;
            fastEnvelope = 0.0;
            slowEnvelope = 0.0;
            influence = {};
            resetHookState();
            reseedWalks();
        }

        // Hook 3's random movement starts from this seed.
        void setSeed(std::uint64_t newSeed) noexcept
        {
            seed = newSeed;
            reseedWalks();
        }

        // The hook strengths, as worked out from the knobs. Smoothed here over 50 ms.
        void setInfluences(const PressureInfluences& target) noexcept { influenceTarget = target; }
        const PressureInfluences& smoothedInfluences() const noexcept { return influence; }

        // The clipper and folder as the hooks have bent them. Call once per sample and hand the result to Heat.
        // With no hook on this is exactly the shaper of the controls.
        PressureShaper effectiveShaper() const noexcept
        {
            PressureShaper out = controls.shaper;

            if (influence.harden > 0.0)
            {
                out.clipKneeDb *= kneeFactor;
                out.negativeScale = 1.0 - pressureHardenNegative * influence.harden;
            }

            if (influence.wander > 0.0)
                out.ceilingScale = ceilingScaleNow;

            return out;
        }

        // For the tests.
        double thresholdOffsetDb() const noexcept { return thresholdOffset; }
        double ceilingScale() const noexcept { return ceilingScaleNow; }
        double effectiveKneeDb() const noexcept { return influence.any() ? effectiveComp.kneeDb : controls.comp.kneeDb; }
        double effectiveReleaseSeconds() const noexcept { return controls.comp.releaseSeconds * releaseScale; }

        void setSettings(const PressureSettings& s) noexcept
        {
            PressureControls c = controls;
            c.comp = s;
            setControls(c);
        }

        // Call at control rate. Cheap when nothing changed.
        void setControls(const PressureControls& c) noexcept
        {
            const bool timesChanged = c.comp.attackSeconds != controls.comp.attackSeconds
                                   || c.comp.releaseSeconds != controls.comp.releaseSeconds || ! coefficientsSet;

            controls = c;

            if (timesChanged)
            {
                attackCoef = std::exp(-1.0 / (c.comp.attackSeconds * fs));
                releaseCoef = std::exp(-1.0 / (c.comp.releaseSeconds * fs));

                // The detector lets go in 20 ms, or in a third of the release time if that is shorter,
                // so a short release is not held back by the detector.
                detectorRelease = std::exp(-1.0 / (std::min(0.020, c.comp.releaseSeconds / 3.0) * fs));
                coefficientsSet = true;
            }

            fixedGain = static_cast<float>(std::pow(10.0, (c.preMakeupDb + c.predriveDb) / 20.0));
        }

        const PressureControls& getControls() const noexcept { return controls; }

        // Takes both channels, changes both by the same gain.
        void processStereo(float& left, float& right) noexcept
        {
            const double peak = std::max(std::abs(static_cast<double>(left)),
                                         std::abs(static_cast<double>(right)));

            smoothInfluences();
            const bool hooked = influence.any();
            double detectorPeak = peak;

            if (hooked)
            {
                updateHooks();

                // Hooks 7 and 8: the detector hears through a high-pass at 300 Hz (hook 7, blended in by
                // min(1, strength)) and with the band under 200 Hz added to it (hook 8).
                if (influence.top > 0.0 || influence.pump > 0.0)
                {
                    const double highPass = std::min(1.0, influence.top);
                    const double inputs[2] = { static_cast<double>(left), static_cast<double>(right) };
                    detectorPeak = 0.0;

                    for (size_t c = 0; c < 2; ++c)
                    {
                        topState[c] += (inputs[c] - topState[c]) * topCoef;
                        lowState[c] += (inputs[c] - lowState[c]) * lowCoef;
                        detectorPeak = std::max(detectorPeak, std::abs(inputs[c] - highPass * topState[c] + influence.pump * lowState[c]));
                    }
                }
            }

            envelope = std::max(detectorPeak, envelope * detectorRelease);

            const double levelDb = 20.0 * std::log10(std::max(envelope, 1.0e-9));
            const double target = pressureGainReductionDb(hooked ? effectiveComp : controls.comp, levelDb);

            // More reduction follows the attack time, less follows the release time.
            const double coef = target < reductionDb ? attackCoef : (hooked ? releaseCoefNow : releaseCoef);
            reductionDb = target + coef * (reductionDb - target);

            // Hooks 7 and 8 change what the detector hears, and with it how much the compressor takes. The same
            // compressor with an unchanged detector runs beside it, and the slow average of the difference
            // is put back as gain, so the pumping stays and the average level does not move.
            if (influence.top > 0.0 || influence.pump > 0.0)
            {
                plainEnvelope = std::max(peak, plainEnvelope * detectorRelease);
                const double plainTarget = pressureGainReductionDb(effectiveComp, 20.0 * std::log10(std::max(plainEnvelope, 1.0e-9)));
                plainReduction = plainTarget + (plainTarget < plainReduction ? attackCoef : releaseCoefNow) * (plainReduction - plainTarget);
                matchDifference += ((plainReduction - reductionDb) - matchDifference) * matchCoef;
            }

            float gain = reductionDb == 0.0 ? 1.0f
                                            : static_cast<float>(std::pow(10.0, reductionDb / 20.0));

            if (controls.transientBoostDb > 0.0)
            {
                // A fast and a slow follower of the input. When the fast one runs ahead of the
                // slow one, a transient is passing, and it gets up to the set boost.
                fastEnvelope = peak > fastEnvelope ? peak + fastAttack * (fastEnvelope - peak)
                                                   : peak + fastRelease * (fastEnvelope - peak);
                slowEnvelope = peak > slowEnvelope ? peak + slowAttack * (slowEnvelope - peak)
                                                   : peak + slowRelease * (slowEnvelope - peak);

                const double aheadDb = 20.0 * std::log10(std::max(fastEnvelope, 1.0e-9) / std::max(slowEnvelope, 1.0e-9));
                const double amount = std::max(0.0, std::min(1.0, (aheadDb - 1.5) / 6.0));

                if (amount > 0.0)
                    gain *= static_cast<float>(std::pow(10.0, controls.transientBoostDb * amount / 20.0));
            }

            gain *= fixedGain;

            if (hooked && hookMakeup != 1.0f)
                gain *= hookMakeup;

            if (hooked && matchGain != 1.0f)
                gain *= matchGain;

            left *= gain;
            right *= gain;
        }

        // For the tests and, later, for meters.
        double gainReductionDb() const noexcept { return reductionDb; }

    private:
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

            glide(influence.wander, influenceTarget.wander);
            glide(influence.harden, influenceTarget.harden);
            glide(influence.top, influenceTarget.top);
            glide(influence.pump, influenceTarget.pump);

            // A hook that has ended starts clean the next time.
            if (influence.top == 0.0) topState = { 0.0, 0.0 };
            if (influence.pump == 0.0) lowState = { 0.0, 0.0 };

            if (influence.top == 0.0 && influence.pump == 0.0)
            {
                plainEnvelope = plainReduction = matchDifference = 0.0;
                matchGain = 1.0f;
            }

            if (influence.wander == 0.0)
            {
                thresholdOffset = 0.0;
                ceilingScaleNow = 1.0;
            }

            if (influence.harden == 0.0)
                kneeFactor = 1.0;

            if (! influence.any())
                resetHookState();
        }

        // The hooks' control values, from the smoothed strengths. The walks glide every sample. The values that cost an
        // exp or a pow are redone every 8 samples.
        void updateHooks() noexcept
        {
            if (influence.wander > 0.0)
            {
                if (walkCounter == 0)
                {
                    for (size_t i = 0; i < 2; ++i)
                    {
                        walkCurrent[i] = walkTarget[i];
                        walkTarget[i] = walks[i].step(hookRng);
                        walkStep[i] = (walkTarget[i] - walkCurrent[i]) / 32.0;
                    }
                }

                for (size_t i = 0; i < 2; ++i)
                    walkCurrent[i] += walkStep[i];

                walkCounter = (walkCounter + 1) & 31;
                thresholdOffset = pressureWanderDb * influence.wander * walkCurrent[0];
                ceilingScaleNow = std::pow(10.0, pressureWanderDb * influence.wander * walkCurrent[1] / 20.0);
            }

            if ((hookCounter++ & 7) != 0)
                return;

            kneeFactor = std::max(0.1, 1.0 - pressureHardenKnee * influence.harden);
            releaseScale = std::max(0.2, 1.0 - pressureHardenRelease * influence.harden) * (1.0 + pressurePumpRelease * influence.pump);
            releaseCoefNow = std::exp(-1.0 / (controls.comp.releaseSeconds * releaseScale * fs));

            effectiveComp = controls.comp;
            effectiveComp.thresholdDb += thresholdOffset;
            effectiveComp.kneeDb = controls.comp.kneeDb * kneeFactor;

            // A harder knee takes a different amount at the reference level. Put that back, so hook 4 changes the
            // shape of the compression and not the level. Hook 3's wander is not put back: it is the point of it.
            PressureSettings kneeOnly = controls.comp;
            kneeOnly.kneeDb = effectiveComp.kneeDb;
            const double lost = pressureGainReductionDb(controls.comp, pressureReferenceLevelDb) - pressureGainReductionDb(kneeOnly, pressureReferenceLevelDb);
            hookMakeup = lost == 0.0 ? 1.0f : static_cast<float>(std::pow(10.0, lost / 20.0));

            const double matchDb = std::max(-12.0, std::min(12.0, matchDifference));
            matchGain = matchDb == 0.0 ? 1.0f : static_cast<float>(std::pow(10.0, matchDb / 20.0));
        }

        void resetHookState() noexcept
        {
            topState = lowState = { 0.0, 0.0 };
            thresholdOffset = 0.0;
            ceilingScaleNow = 1.0;
            kneeFactor = 1.0;
            releaseScale = 1.0;
            hookMakeup = 1.0f;
            matchGain = 1.0f;
            plainEnvelope = plainReduction = matchDifference = 0.0;
            hookCounter = 0;
            effectiveComp = controls.comp;
            releaseCoefNow = releaseCoef;
        }

        void reseedWalks() noexcept
        {
            hookRng.reseed(seed ^ 0x7f4a7c15u);
            const double step = 32.0 / fs;
            walks[0].setup(0.4, step, 0.5, 1.0);        // threshold
            walks[1].setup(2.5, step, 0.5, 1.0);        // clip level
            walks[0].reset();
            walks[1].reset();
            walkCurrent.fill(0.0);
            walkTarget.fill(0.0);
            walkStep.fill(0.0);
            walkCounter = 0;
        }

        double fs = 48000.0;
        PressureControls controls;
        bool coefficientsSet = false;
        float fixedGain = 1.0f;
        double detectorRelease = 0.999;
        double fastAttack = 0.98, fastRelease = 0.999, slowAttack = 0.999, slowRelease = 0.9998;
        double attackCoef = 0.998, releaseCoef = 0.9998;
        double envelope = 0.0;
        double reductionDb = 0.0;
        double fastEnvelope = 0.0, slowEnvelope = 0.0;

        // Influence hooks (Influence.h).
        PressureInfluences influence, influenceTarget;
        double influenceCoef = 0.0004, topCoef = 0.04, lowCoef = 0.026;
        std::array<double, 2> topState { 0.0, 0.0 }, lowState { 0.0, 0.0 };
        PressureSettings effectiveComp;
        double releaseCoefNow = 0.9998, releaseScale = 1.0, kneeFactor = 1.0;
        float hookMakeup = 1.0f, matchGain = 1.0f;
        double plainEnvelope = 0.0, plainReduction = 0.0, matchDifference = 0.0, matchCoef = 0.00004;
        int hookCounter = 0, walkCounter = 0;
        double thresholdOffset = 0.0, ceilingScaleNow = 1.0;
        std::uint64_t seed = 1;
        Rng hookRng;
        std::array<BoundedWalk, 2> walks;
        std::array<double, 2> walkCurrent {}, walkTarget {}, walkStep {};
    };
}
