#pragma once

// MASS: how substantial the sound feels.
//
// One knob, two different states either side of Simmer at 12 o'clock.
//
//   Erosion (left)       removes or destabilises substance: the low band dips on loud
//                        passages (a level-dependent gain, not a filter), a notch-like
//                        hollow opens in the low-mid, the top is lifted a little, and the
//                        band corners wander on bounded random walks.
//   Simmer (centre)      natural body: nothing is changed.
//   Compaction (right)   concentrates substance: the low band goes through its own
//                        saturator and gains level, the low-mid is compressed, and the
//                        low end narrows towards mono.
//
// The signal is split into three bands (LR4 corners near 150 Hz and 600 Hz), each band
// is processed, and the bands are added back together. With no processing the three
// bands add up to the input with a flat magnitude and an allpass phase, so the sound
// is the same but its waveform is rotated a little around the corners. The filters
// always run, so they are warm when the knob leaves 12 o'clock, and the processed
// signal fades in over 30 ms so nothing clicks. At exactly 12 o'clock, once the fade
// has finished, the input passes through untouched, so Simmer is bit for bit unchanged.
//
// Both channels share the same random movement and the same detectors (linked), so a
// mono input stays exactly mono until the low end is narrowed, and then it still does.
// No lookahead: no latency. Silence in gives exactly silence out.
//
// Four influence hooks reach Mass from the other primaries (Influence.h). Each is off, and
// then bit for bit invisible, at strength 0:
//   hook 1  (Fracture)    the band corners and a phase rotation of the low band jitter on their
//                         own bounded walks, so the weight feels unstable
//   hook 2  (Combustion)  the low band gains an even-harmonic bias: its rectified copy is added
//                         before the saturator, so bass grows an octave-up halo
//   hook 11 (Implosion)   the low band pinches by up to 4 dB under load
//   hook 12 (Rupture)     the low band is clipped against its own peak, the clip level falling
//                         3 dB below it, so the bass tears open
//
// This file uses only the C++ standard library.

#include "Crossover.h"
#include "Heat.h"
#include "OrganicMod.h"
#include "Pressure.h"
#include "Travel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace caldera
{
    constexpr double massLowerHz = 150.0;
    constexpr double massUpperHz = 600.0;
    constexpr double massHollowHz = 300.0;
    constexpr double massShelfHz = 4000.0;

    struct MassControls
    {
        // Erosion
        double lowDipDb = 0.0;           // most the low band can dip, on loud passages
        double hollowBlend = 0.0;        // allpass blended into the low-mid, 0.5 is a deep notch
        double shelfDb = 0.0;            // lift above 4 kHz
        double cornerWander = 0.0;       // most the corners wander, as a fraction
        double highShapeAmount = 0.0;    // the top saturated, so what Erosion exposes is brittle
        double highDrive = 2.5;

        // Compaction
        double lowShapeAmount = 0.0;     // 0 off, 1 fully saturated
        double lowDrive = 1.5;
        double lowAsymmetry = 0.2;
        double lowGainDb = 0.0;
        double sideGain = 1.0;           // 1 leaves the low end wide, 0 makes it mono
        double midRatio = 1.0;           // compressor on the low-mid
        double midShapeAmount = 0.0;     // the low-mid saturated, for density
        double midDrive = 3.0;
        double midGainDb = 0.0;

        bool active() const noexcept
        {
            return lowDipDb > 0.0 || hollowBlend > 0.0 || shelfDb > 0.0 || lowShapeAmount > 0.0 || lowGainDb > 0.0
                || sideGain < 1.0 || midRatio > 1.0 || highShapeAmount > 0.0 || midShapeAmount > 0.0 || midGainDb > 0.0;
        }
    };

    // Strengths of the four hooks into Mass, 0 to 1.5. 1 is the designed size.
    struct MassInfluences
    {
        double jitter = 0.0;     // hook 1, from Fracture
        double halo = 0.0;       // hook 2, from Combustion
        double pinch = 0.0;      // hook 11, from Implosion
        double tear = 0.0;       // hook 12, from Rupture

        bool any() const noexcept { return jitter > 0.0 || halo > 0.0 || pinch > 0.0 || tear > 0.0; }
    };

    // Sizes at strength 1.
    constexpr double massJitterCorner = 0.15;        // corners wander up to 15% (times the walk, which stays inside +/-1)
    constexpr double massJitterPhase = 0.15;         // the low band's phase-rotation corner wanders up to 15%
    constexpr double massHaloLevel = 0.4;            // rectified low band added before the saturator, as a fraction
    constexpr double massPinchDb = 4.0;              // most the low band pinches under load
    constexpr double massTearDb = 3.0;               // clip level below the low band's own peak

    constexpr double massMidThresholdDb = -25.5;
    constexpr double massMidKneeDb = 6.0;

    // knob is the panel position, 0 to 1, with 0.5 at 12 o'clock.
    inline MassControls massMapping(double knob) noexcept
    {
        MassControls c;

        const double p = 2.0 * std::max(0.0, std::min(1.0, knob)) - 1.0;
        const double e = effectTravel(std::abs(p));    // 0 at 12 o'clock, 1 at 80% of turn, 1.30 at the end

        if (e <= 0.0)
            return c;

        if (p < 0.0)
        {
            // Erosion.
            c.lowDipDb = 24.0 * e;
            c.hollowBlend = 0.5 * e;
            c.shelfDb = 5.0 * e;
            c.cornerWander = 0.3 * e;
            c.highShapeAmount = std::min(1.0, e / 0.5);
        }
        else
        {
            // Compaction.
            c.lowShapeAmount = std::min(1.0, e / 0.5);
            c.lowDrive = travelSize(1.5, 10.0, e);
            c.lowGainDb = 12.0 * e;
            c.sideGain = std::max(0.0, 1.0 - 0.8 * e);
            c.midRatio = 1.0 + 2.0 * e;
            c.midShapeAmount = std::min(1.0, e / 0.5);
            c.midGainDb = 4.0 * e;
        }

        return c;
    }

    // Same curve as softClip in DspCommon, in double: linear up to 0.7, then tanh towards 1.
    inline double softClipDouble(double x) noexcept
    {
        const double m = std::abs(x);

        if (m <= 0.7)
            return x;

        return std::copysign(0.7 + 0.3 * std::tanh((m - 0.7) / 0.3), x);
    }

    //==========================================================================
    class MassEngine
    {
    public:
        void prepare(double sampleRate) noexcept
        {
            fs = sampleRate;
            lowDetectorRelease = std::exp(-1.0 / (0.100 * fs));
            midDetectorRelease = std::exp(-1.0 / (0.020 * fs));
            dipAttack = std::exp(-1.0 / (0.010 * fs));
            dipRelease = std::exp(-1.0 / (0.150 * fs));
            midAttack = std::exp(-1.0 / (0.030 * fs));
            midRelease = std::exp(-1.0 / (0.250 * fs));
            dcCoef = std::exp(-6.283185307179586 * 10.0 / fs);
            blendCoef = 1.0 - std::exp(-1.0 / (0.030 * fs));
            shelfCoef = std::exp(-6.283185307179586 * massShelfHz / fs);
            influenceCoef = 1.0 - std::exp(-1.0 / (0.050 * fs));
            pinchDetectorRelease = std::exp(-1.0 / (0.100 * fs));
            pinchAttack = std::exp(-1.0 / (0.015 * fs));
            pinchRelease = std::exp(-1.0 / (0.200 * fs));
            tearRelease = std::exp(-1.0 / (0.120 * fs));
            jitterCoefHome = allpassCoefficient(massLowerHz);
            jitterCoefNow = jitterCoefHome;
            retuneAll(0.0, 0.0, 0.0);
            setSeed(seed);
            reset();
        }

        void reset() noexcept
        {
            for (auto& c : crossover)
                c.reset();

            for (auto& a : hollow)
                a = {};

            blend = 0.0;
            lowEnvelope = midEnvelope = 0.0;
            dipDb = 0.0;
            midReductionDb_ = 0.0;
            dcX1 = dcY1 = { 0.0, 0.0 };
            highDcX1 = highDcY1 = midDcX1 = midDcY1 = { 0.0, 0.0 };
            shelfState = { 0.0, 0.0 };
            influence = {};
            resetHookState();
            reseedWalks();
        }

        void setControls(const MassControls& c) noexcept
        {
            controls = c;

            if (c.active())
                fadeControls = c;
        }

        void setSeed(std::uint64_t newSeed) noexcept
        {
            seed = newSeed;
            reseedWalks();
        }

        // The hook strengths, as worked out from the knobs. Smoothed here over 50 ms.
        void setInfluences(const MassInfluences& target) noexcept { influenceTarget = target; }
        const MassInfluences& smoothedInfluences() const noexcept { return influence; }

        // For the tests.
        double lowerCornerHz() const noexcept { return currentLower; }
        double upperCornerHz() const noexcept { return currentUpper; }
        double hollowHz() const noexcept { return currentHollow; }
        double midReductionDb() const noexcept { return midReductionDb_; }
        double erosionWalkValue(size_t i) const noexcept { return walkCurrent[i]; }
        double pinchGainDb() const noexcept { return pinchDb; }

        void processStereo(float& left, float& right) noexcept
        {
            const bool active = controls.active();

            // While the processing fades out at 12 o'clock it keeps the settings it had.
            const MassControls& ctl = active ? controls : fadeControls;

            // The processed signal fades in and out over about 30 ms.
            const double blendTarget = active ? 1.0 : 0.0;
            blend += (blendTarget - blend) * blendCoef;

            if (std::abs(blendTarget - blend) < 1.0e-6)
                blend = blendTarget;

            // The four hook strengths glide to their targets over 50 ms. At 0 they are exactly 0.
            smoothInfluences();

            // The corners wander for Erosion and for hook 1 (Fracture), each on its own walks, which step
            // every 32 samples and glide between steps. When all wander ends, the corners go back to their
            // home values once.
            const bool erosionWander = ctl.cornerWander > 0.0;
            const bool jitterOn = influence.jitter > 0.0;
            const bool resting = ! active && blend == 0.0;

            if (! resting && (erosionWander || jitterOn))
            {
                if (controlCounter == 0)
                {
                    if (erosionWander)
                    {
                        for (size_t i = 0; i < 3; ++i)
                        {
                            walkCurrent[i] = walkTarget[i];
                            walkTarget[i] = walks[i].step(rng);
                            walkStep[i] = (walkTarget[i] - walkCurrent[i]) / 32.0;
                        }
                    }

                    if (jitterOn)
                    {
                        for (size_t i = 0; i < 3; ++i)
                        {
                            jitterCurrent[i] = jitterTarget[i];
                            jitterTarget[i] = jitterWalks[i].step(hookRng);
                            jitterStep[i] = (jitterTarget[i] - jitterCurrent[i]) / 32.0;
                        }
                    }
                }

                if (erosionWander)
                    for (size_t i = 0; i < 3; ++i)
                        walkCurrent[i] += walkStep[i];

                if (jitterOn)
                    for (size_t i = 0; i < 3; ++i)
                        jitterCurrent[i] += jitterStep[i];

                if ((controlCounter & 7) == 0)
                {
                    const double jitterCorner = massJitterCorner * influence.jitter;

                    retuneAll(ctl.cornerWander * walkCurrent[0] + jitterCorner * jitterCurrent[0],
                              ctl.cornerWander * walkCurrent[1] + jitterCorner * jitterCurrent[1],
                              ctl.cornerWander * walkCurrent[2]);

                    if (jitterOn)
                        retuneJitterAllpass(massJitterPhase * influence.jitter * jitterCurrent[2]);
                }

                controlCounter = (controlCounter + 1) & 31;
                cornersAtHome = false;
            }
            else if (! cornersAtHome)
            {
                retuneAll(0.0, 0.0, 0.0);
                cornersAtHome = true;
            }

            const double in[2] = { static_cast<double>(left), static_cast<double>(right) };
            double lo[2], mid[2], hi[2];

            // The bands always run, so the filters are warm whenever the knob leaves 12 o'clock.
            for (size_t c = 0; c < 2; ++c)
                crossover[c].process(in[c], lo[c], mid[c], hi[c]);

            // At 12 o'clock, with the fade finished, the input passes through untouched.
            if (blend == 0.0)
            {
                if (influence.any() || hooksDirty)
                    resetHookState();

                return;
            }

            // Hook 11 (Implosion): how loud the low band is as it arrives, before anything below changes it.
            double pinchLevelDb = -200.0;

            if (influence.pinch > 0.0)
            {
                const double peak = std::max(std::abs(lo[0]), std::abs(lo[1]));
                pinchEnvelope = std::max(peak, pinchEnvelope * pinchDetectorRelease);
                pinchLevelDb = 20.0 * std::log10(std::max(pinchEnvelope, 1.0e-9));
                hooksDirty = true;
            }

            // Hook 1 (Fracture): the low band's phase rotation jitters. The difference between an allpass at
            // a wandering corner and the same allpass at home is added, so it is exactly 0 when the walk is 0.
            if (influence.jitter > 0.0)
            {
                for (size_t c = 0; c < 2; ++c)
                {
                    const double moving = jitterAllpass[c].process(lo[c], jitterCoefNow);
                    const double home = homeAllpass[c].process(lo[c], jitterCoefHome);
                    lo[c] += moving - home;
                }

                hooksDirty = true;
            }

            // The bands, processed in place and added back together at the end.
            //----------------------------------------------------------------------
            // Erosion: the low band dips with its own level.
            if (ctl.lowDipDb > 0.0)
            {
                const double peak = std::max(std::abs(lo[0]), std::abs(lo[1]));
                lowEnvelope = std::max(peak, lowEnvelope * lowDetectorRelease);

                const double levelDb = 20.0 * std::log10(std::max(lowEnvelope, 1.0e-9));
                const double u = std::max(0.0, std::min(1.0, (levelDb + 30.0) / 24.0));
                const double target = -ctl.lowDipDb * u * u * (3.0 - 2.0 * u);
                const double coef = target < dipDb ? dipAttack : dipRelease;
                dipDb = target + coef * (dipDb - target);

                const double gain = dipDb == 0.0 ? 1.0 : std::pow(10.0, dipDb / 20.0);

                for (size_t c = 0; c < 2; ++c)
                    lo[c] *= gain;
            }

            // Erosion: a second-order allpass blended into the low-mid opens a hollow near its centre.
            if (ctl.hollowBlend > 0.0)
            {
                for (size_t c = 0; c < 2; ++c)
                    mid[c] += ctl.hollowBlend * (hollow[c].process(mid[c], hollowCoef) - mid[c]);
            }

            // Erosion: a gentle lift above 4 kHz, as the high band's own high-pass times the gain.
            if (ctl.shelfDb > 0.0)
            {
                const double shelfGain = std::pow(10.0, ctl.shelfDb / 20.0) - 1.0;

                for (size_t c = 0; c < 2; ++c)
                {
                    // First-order high-pass of the high band.
                    const double lp = (1.0 - shelfCoef) * hi[c] + shelfCoef * shelfState[c];
                    shelfState[c] = lp;
                    hi[c] += shelfGain * (hi[c] - lp);
                }
            }

            // Erosion: the top is saturated, so what the dip exposes is brittle.
            if (ctl.highShapeAmount > 0.0)
            {
                for (size_t c = 0; c < 2; ++c)
                {
                    const double shaped = heatShape(hi[c], ctl.highDrive, 0.1);
                    const double blocked = shaped - highDcX1[c] + dcCoef * highDcY1[c];
                    highDcX1[c] = shaped;
                    highDcY1[c] = blocked;
                    hi[c] += ctl.highShapeAmount * (blocked - hi[c]);
                }
            }

            //----------------------------------------------------------------------
            // Compaction: the low band through its own saturator, with a gain.
            if (ctl.lowShapeAmount > 0.0 || ctl.lowGainDb > 0.0 || ctl.sideGain < 1.0 || influence.halo > 0.0)
            {
                const double gain = std::pow(10.0, ctl.lowGainDb / 20.0);

                for (size_t c = 0; c < 2; ++c)
                {
                    // Hook 2 (Combustion): the low band gains an even-harmonic bias. Its rectified copy, with
                    // the offset removed by a 10 Hz DC blocker, is added before the saturator, so the two
                    // halves of the wave are driven unequally. With no saturator (Erosion) it is the plain
                    // rectified octave. Bounded by the saturator, so a loud bass cannot run away.
                    double pre = lo[c];

                    if (influence.halo > 0.0)
                    {
                        const double rectified = std::abs(lo[c]);
                        const double blocked = rectified - haloX1[c] + dcCoef * haloY1[c];
                        haloX1[c] = rectified;
                        haloY1[c] = blocked;
                        pre = lo[c] + massHaloLevel * influence.halo * blocked;
                        hooksDirty = true;
                    }

                    double v = pre;

                    if (ctl.lowShapeAmount > 0.0)
                    {
                        const double shaped = heatShape(pre, ctl.lowDrive, ctl.lowAsymmetry);

                        // 10 Hz DC blocker on the shaped band, since the asymmetry makes offset.
                        const double blocked = shaped - dcX1[c] + dcCoef * dcY1[c];
                        dcX1[c] = shaped;
                        dcY1[c] = blocked;

                        v = pre + ctl.lowShapeAmount * (blocked - pre);
                    }

                    lo[c] = v * gain;
                }

                // Narrow the low end towards mono.
                if (ctl.sideGain < 1.0)
                {
                    const double m = 0.5 * (lo[0] + lo[1]), s = 0.5 * (lo[0] - lo[1]) * ctl.sideGain;
                    lo[0] = m + s;
                    lo[1] = m - s;
                }
            }

            // Hook 11 (Implosion): the low band takes more gain reduction the louder it arrives.
            if (influence.pinch > 0.0)
            {
                const double u = std::max(0.0, std::min(1.0, (pinchLevelDb + 30.0) / 24.0));
                const double target = -massPinchDb * influence.pinch * u * u * (3.0 - 2.0 * u);
                const double coef = target < pinchDb ? pinchAttack : pinchRelease;
                pinchDb = target + coef * (pinchDb - target);

                const double gain = pinchDb == 0.0 ? 1.0 : std::pow(10.0, pinchDb / 20.0);

                for (size_t c = 0; c < 2; ++c)
                    lo[c] *= gain;
            }

            // Hook 12 (Rupture): the low band is clipped against its own recent peak. The clip level sits
            // 3 dB x strength below that peak, and the clipped signal is blended in by min(1, strength),
            // so the effect grows from nothing. One detector for both channels keeps the image.
            if (influence.tear > 0.0)
            {
                const double peak = std::max(std::abs(lo[0]), std::abs(lo[1]));
                tearEnvelope = std::max(peak, tearEnvelope * tearRelease);

                const double ceiling = std::max(1.0e-12, tearEnvelope * std::pow(10.0, -massTearDb * influence.tear / 20.0));
                const double amount = std::min(1.0, influence.tear);

                for (size_t c = 0; c < 2; ++c)
                    lo[c] += amount * (ceiling * softClipDouble(lo[c] / ceiling) - lo[c]);

                hooksDirty = true;
            }

            // Compaction: the low-mid is saturated for density, with a little gain.
            if (ctl.midShapeAmount > 0.0 || ctl.midGainDb > 0.0)
            {
                const double gain = std::pow(10.0, ctl.midGainDb / 20.0);

                for (size_t c = 0; c < 2; ++c)
                {
                    const double shaped = heatShape(mid[c], ctl.midDrive, 0.15);
                    const double blocked = shaped - midDcX1[c] + dcCoef * midDcY1[c];
                    midDcX1[c] = shaped;
                    midDcY1[c] = blocked;
                    mid[c] = (mid[c] + ctl.midShapeAmount * (blocked - mid[c])) * gain;
                }
            }

            // Compaction: the low-mid is compressed, one linked detector for both channels.
            if (ctl.midRatio > 1.0)
            {
                const double peak = std::max(std::abs(mid[0]), std::abs(mid[1]));
                midEnvelope = std::max(peak, midEnvelope * midDetectorRelease);

                PressureSettings s;
                s.thresholdDb = massMidThresholdDb;
                s.ratio = ctl.midRatio;
                s.kneeDb = massMidKneeDb;

                const double levelDb = 20.0 * std::log10(std::max(midEnvelope, 1.0e-9));
                const double target = pressureGainReductionDb(s, levelDb);
                const double coef = target < midReductionDb_ ? midAttack : midRelease;
                midReductionDb_ = target + coef * (midReductionDb_ - target);

                const double gain = midReductionDb_ == 0.0 ? 1.0 : std::pow(10.0, midReductionDb_ / 20.0);

                for (size_t c = 0; c < 2; ++c)
                    mid[c] *= gain;
            }

            left = static_cast<float>(in[0] + blend * (lo[0] + mid[0] + hi[0] - in[0]));
            right = static_cast<float>(in[1] + blend * (lo[1] + mid[1] + hi[1] - in[1]));
        }

    private:
        struct Allpass2
        {
            double z1 = 0.0, z2 = 0.0;

            struct Coefficients { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

            double process(double x, const Coefficients& k) noexcept
            {
                const double y = k.b0 * x + z1;
                z1 = k.b1 * x - k.a1 * y + z2;
                z2 = k.b2 * x - k.a2 * y;
                return y;
            }
        };

        // wander* are fractions: the corner is its home value times (1 + wander).
        void retuneAll(double wanderLower, double wanderUpper, double wanderHollow) noexcept
        {
            currentLower = std::max(60.0, std::min(300.0, massLowerHz * (1.0 + wanderLower)));
            currentUpper = std::max(2.0 * currentLower, std::min(1200.0, massUpperHz * (1.0 + wanderUpper)));
            currentHollow = massHollowHz * (1.0 + wanderHollow);

            for (auto& c : crossover)
                c.retune(fs, currentLower, currentUpper);

            // RBJ allpass, Q = 0.8.
            const double w0 = 6.283185307179586 * currentHollow / fs;
            const double alpha = std::sin(w0) / (2.0 * 0.8);
            const double a0 = 1.0 + alpha;
            hollowCoef.b0 = (1.0 - alpha) / a0;
            hollowCoef.b1 = -2.0 * std::cos(w0) / a0;
            hollowCoef.b2 = 1.0;
            hollowCoef.a1 = hollowCoef.b1;
            hollowCoef.a2 = hollowCoef.b0;
        }

        void smoothInfluences() noexcept
        {
            const auto glide = [this](double& now, double target) noexcept
            {
                if (target == 0.0 && now < 1.0e-6)
                    now = 0.0;
                else
                    now += (target - now) * influenceCoef;
            };

            const bool hadJitter = influence.jitter > 0.0;

            glide(influence.jitter, influenceTarget.jitter);
            glide(influence.halo, influenceTarget.halo);
            glide(influence.pinch, influenceTarget.pinch);
            glide(influence.tear, influenceTarget.tear);

            // A hook that has ended starts clean the next time, so nothing stale comes back.
            if (hadJitter && influence.jitter == 0.0)
            {
                for (auto& a : jitterAllpass) a = {};
                for (auto& a : homeAllpass) a = {};
                jitterCoefNow = jitterCoefHome;
            }

            if (influence.halo == 0.0) haloX1 = haloY1 = { 0.0, 0.0 };
            if (influence.pinch == 0.0) { pinchEnvelope = 0.0; pinchDb = 0.0; }
            if (influence.tear == 0.0) tearEnvelope = 0.0;
        }

        void resetHookState() noexcept
        {
            haloX1 = haloY1 = { 0.0, 0.0 };
            pinchEnvelope = pinchDb = tearEnvelope = 0.0;

            for (auto& a : jitterAllpass) a = {};
            for (auto& a : homeAllpass) a = {};

            jitterCoefNow = jitterCoefHome;
            hooksDirty = false;
        }

        // First-order allpass coefficient for a corner in Hz.
        double allpassCoefficient(double hz) const noexcept
        {
            const double t = std::tan(3.141592653589793 * std::min(hz, 0.45 * fs) / fs);
            return (t - 1.0) / (t + 1.0);
        }

        // wander is a fraction: the corner is its home value times (1 + wander).
        void retuneJitterAllpass(double wander) noexcept
        {
            jitterCoefNow = allpassCoefficient(massLowerHz * (1.0 + wander));
        }

        void reseedWalks() noexcept
        {
            rng.reseed(seed ^ 0x5bd1e995u);
            const double step = 32.0 / fs;
            const double corner[3] = { 0.05, 0.2, 0.5 };

            for (size_t i = 0; i < 3; ++i)
            {
                walks[i].setup(corner[i], step, 0.5, 1.0);
                walks[i].reset();
            }

            walkCurrent.fill(0.0);
            walkTarget.fill(0.0);
            walkStep.fill(0.0);
            controlCounter = 0;

            // Hook 1 has its own random stream, so Erosion's sequence is the same with it on or off.
            hookRng.reseed(seed ^ 0x9e3779b1u);
            const double hookCorner[3] = { 0.08, 0.30, 0.90 };

            for (size_t i = 0; i < 3; ++i)
            {
                jitterWalks[i].setup(hookCorner[i], step, 0.5, 1.0);
                jitterWalks[i].reset();
            }

            jitterCurrent.fill(0.0);
            jitterTarget.fill(0.0);
            jitterStep.fill(0.0);
        }

        double fs = 48000.0;
        MassControls controls, fadeControls;
        double lowDetectorRelease = 0.9998, midDetectorRelease = 0.999;
        double dipAttack = 0.998, dipRelease = 0.9998, midAttack = 0.9993, midRelease = 0.99992;
        double dcCoef = 0.9987, shelfCoef = 0.5, blendCoef = 0.0007, blend = 0.0;
        bool cornersAtHome = true;
        double lowEnvelope = 0.0, midEnvelope = 0.0, dipDb = 0.0, midReductionDb_ = 0.0;
        double currentLower = massLowerHz, currentUpper = massUpperHz, currentHollow = massHollowHz;
        std::array<Crossover3, 2> crossover;
        std::array<Allpass2, 2> hollow;
        Allpass2::Coefficients hollowCoef;
        std::array<double, 2> dcX1 { 0.0, 0.0 }, dcY1 { 0.0, 0.0 }, shelfState { 0.0, 0.0 };
        std::array<double, 2> highDcX1 { 0.0, 0.0 }, highDcY1 { 0.0, 0.0 }, midDcX1 { 0.0, 0.0 }, midDcY1 { 0.0, 0.0 };

        // Influence hooks (Influence.h).
        MassInfluences influence, influenceTarget;
        double influenceCoef = 0.0004;
        bool hooksDirty = false;

        // Hook 1.
        Rng hookRng;
        std::array<BoundedWalk, 3> jitterWalks;
        std::array<double, 3> jitterCurrent {}, jitterTarget {}, jitterStep {};
        struct Allpass1
        {
            double z = 0.0;

            double process(double x, double a) noexcept
            {
                const double y = a * x + z;
                z = x - a * y;
                return y;
            }
        };
        std::array<Allpass1, 2> jitterAllpass, homeAllpass;
        double jitterCoefHome = 0.0, jitterCoefNow = 0.0;

        // Hook 2.
        std::array<double, 2> haloX1 { 0.0, 0.0 }, haloY1 { 0.0, 0.0 };

        // Hook 11.
        double pinchDetectorRelease = 0.9998, pinchAttack = 0.999, pinchRelease = 0.9999;
        double pinchEnvelope = 0.0, pinchDb = 0.0;

        // Hook 12.
        double tearRelease = 0.9998, tearEnvelope = 0.0;

        std::uint64_t seed = 1;
        Rng rng;
        std::array<BoundedWalk, 3> walks;
        std::array<double, 3> walkCurrent {}, walkTarget {}, walkStep {};
        int controlCounter = 0;
    };
}
