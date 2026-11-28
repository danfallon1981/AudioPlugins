#pragma once

// AGE: the condition of the recording.
//
// Not an EQ. Five things change together as the knob moves:
//   bandwidth          2nd-order low-pass, with a low shelf for warmth
//   harmonic character asymmetric saturation, run at 2x the sample rate
//   transient softness a gain dip while the level is rising fast
//   stereo width       mid/side
//
//   7 o'clock   worn, softened, intimate. High frequencies recede, attacks are
//               rounded, the image narrows, and more saturation keeps the body.
//   12 o'clock  well preserved. Lightly aged: a gentle roll-off, a little
//               second harmonic, lightly softened attacks.
//   5 o'clock   fuller and more present, not simply restored. Low warmth,
//               richer even harmonics, a wider image, nearly open top.
//
// No part of this module uses random numbers.
// This file uses only the C++ standard library.

#include <algorithm>
#include <array>
#include <cmath>
#include "DspCommon.h"
#include "OrganicMod.h"
#include "Travel.h"

namespace driftloom
{
    constexpr int ageControlInterval = 32;                 // samples per update
    constexpr double ageKnobSmoothSeconds = 0.05;
    constexpr double ageShelfHz = 120.0;
    constexpr double ageDcBlockHz = 5.0;
    constexpr double ageSoftenWindowSeconds = 0.0107;      // compare level now with level this long ago
    constexpr double ageSoftenAttackSeconds = 0.002;
    constexpr double ageSoftenReleaseSeconds = 0.040;
    constexpr double ageSoftenFloor = 0.001;               // levels below -60 dBFS barely count
    constexpr double ageSoftenDeadband = 0.25;             // rises under 25% are ripple, not attacks

    //==========================================================================
    // Knob position p, -1 (7 o'clock) to +1 (5 o'clock), 0 at 12 o'clock.
    struct AgeSettings
    {
        double lowpassHz;   // -3 dB point of the 2nd-order low-pass
        double shelfDb;     // low shelf at 120 Hz
        double drive;       // saturation drive: more means more odd harmonics
        double asymmetry;   // second harmonic of a sine of amplitude A is about asymmetry x A / 2
        double width;       // side signal gain
        double softenDb;    // most the level dips while it is rising fast
    };

    inline AgeSettings ageMapping(double p) noexcept
    {
        constexpr AgeSettings negative { 4500.0, 0.0, 2.2, 0.100, 0.20, 4.0 };
        constexpr AgeSettings centre   { 14000.0, 0.0, 1.0, 0.055, 1.00, 1.8 };
        constexpr AgeSettings positive { 20000.0, 3.0, 1.2, 0.180, 1.30, 0.5 };

        p = std::max(-1.0, std::min(1.0, p));

        const AgeSettings& far = p < 0.0 ? negative : positive;
        const double u = effectTravel(std::abs(p));   // 0 to 1.25, see Travel.h

        const auto lerp = [u](double a, double b) { return a + (b - a) * u; };

        AgeSettings s;
        s.lowpassHz = centre.lowpassHz * std::pow(far.lowpassHz / centre.lowpassHz, u);
        s.shelfDb = lerp(centre.shelfDb, far.shelfDb);
        s.drive = lerp(centre.drive, far.drive);
        s.asymmetry = lerp(centre.asymmetry, far.asymmetry);
        s.width = std::max(0.0, lerp(centre.width, far.width));          // mono at the far end of the headroom
        s.softenDb = std::max(0.0, lerp(centre.softenDb, far.softenDb));

        return s;
    }

    //==========================================================================
    // Direct form II transposed biquad.
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        double process(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        void reset() noexcept { z1 = z2 = 0.0; }

        // RBJ cookbook, Butterworth Q.
        void setLowpass(double hz, double sampleRate) noexcept
        {
            hz = std::min(hz, 0.45 * sampleRate);

            const double w0 = 6.283185307179586 * hz / sampleRate;
            const double c = std::cos(w0);
            const double alpha = std::sin(w0) / (2.0 * 0.7071067811865476);
            const double a0 = 1.0 + alpha;

            b0 = (1.0 - c) * 0.5 / a0;
            b1 = (1.0 - c) / a0;
            b2 = b0;
            a1 = -2.0 * c / a0;
            a2 = (1.0 - alpha) / a0;
        }

        // RBJ cookbook low shelf, slope 1. 0 dB gives an exact pass-through.
        void setLowShelf(double hz, double sampleRate, double gainDb) noexcept
        {
            const double A = std::pow(10.0, gainDb / 40.0);
            const double w0 = 6.283185307179586 * hz / sampleRate;
            const double c = std::cos(w0);
            const double alpha = std::sin(w0) * 0.5 * std::sqrt(2.0);   // S = 1
            const double t = 2.0 * std::sqrt(A) * alpha;

            const double a0 = (A + 1.0) + (A - 1.0) * c + t;

            b0 = A * ((A + 1.0) - (A - 1.0) * c + t) / a0;
            b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * c) / a0;
            b2 = A * ((A + 1.0) - (A - 1.0) * c - t) / a0;
            a1 = -2.0 * ((A - 1.0) + (A + 1.0) * c) / a0;
            a2 = ((A + 1.0) + (A - 1.0) * c - t) / a0;
        }
    };

    //==========================================================================
    // 2x oversampling with two allpass paths (a half-band IIR filter). No
    // latency in samples. Coefficients come from an optimisation: -3 dB at a
    // quarter of the oversampled rate, flat to 0.21 of it (20 kHz at 96 kHz),
    // at least 63 dB down from 0.29 of it (27.8 kHz at 96 kHz).
    class HalfBand
    {
    public:
        // Takes one sample, gives two at twice the rate.
        void up(double x, double& even, double& odd) noexcept
        {
            even = x;
            odd = x;

            for (auto& s : upA)
                even = s.process(even);

            for (auto& s : upB)
                odd = s.process(odd);
        }

        // Takes two samples at twice the rate, gives one.
        double down(double even, double odd) noexcept
        {
            double a = even, b = previousOdd;

            for (auto& s : downA)
                a = s.process(a);

            for (auto& s : downB)
                b = s.process(b);

            previousOdd = odd;

            return 0.5 * (a + b);
        }

        void reset() noexcept
        {
            for (auto* group : { &upA, &upB, &downA, &downB })
                for (auto& s : *group)
                    s.x1 = s.y1 = 0.0;

            previousOdd = 0.0;
        }

    private:
        struct Section
        {
            double c;
            double x1 = 0, y1 = 0;

            double process(double x) noexcept
            {
                const double y = c * (x - y1) + x1;
                x1 = x;
                y1 = y;
                return y;
            }
        };

        static constexpr double a0c = 0.09201400349829628, a1c = 0.5845605671592142;
        static constexpr double b0c = 0.31717919361263025, b1c = 0.8542336489475184;

        std::array<Section, 2> upA { Section { a0c }, Section { a1c } };
        std::array<Section, 2> upB { Section { b0c }, Section { b1c } };
        std::array<Section, 2> downA { Section { a0c }, Section { a1c } };
        std::array<Section, 2> downB { Section { b0c }, Section { b1c } };
        double previousOdd = 0.0;
    };

    // Asymmetric soft saturation. For small signals it is x + asymmetry x^2, so
    // a sine of amplitude A gets a second harmonic of asymmetry x A / 2.
    // tanh bends it over at high levels.
    inline double ageShape(double x, double drive, double asymmetry) noexcept
    {
        return std::tanh(drive * (x + asymmetry * x * x)) / drive;
    }

    //==========================================================================
    class AgeEngine
    {
    public:
        void prepare(double sampleRate, std::uint64_t seed = 1)
        {
            fs = sampleRate;
            knobCoef = 1.0 - std::exp(-static_cast<double>(ageControlInterval) / (ageKnobSmoothSeconds * sampleRate));
            dcCoef = 1.0 - 6.283185307179586 * ageDcBlockHz / sampleRate;

            follower.prepare(sampleRate, ageSoftenAttackSeconds, ageSoftenReleaseSeconds);

            const double stepsPerWindow = ageSoftenWindowSeconds * sampleRate / static_cast<double>(ageControlInterval);
            historyLength = std::max(2, std::min(static_cast<int>(history.size()), static_cast<int>(std::lround(stepsPerWindow))));

            restart(seed);
        }

        void reset(std::uint64_t seed = 1) { restart(seed); }

        void setKnob(double p) noexcept { targetKnob = std::max(-1.0, std::min(1.0, p)); }

        // Influence from Dust (Age turned positive): the saturation drive picks up a little noise.
        // n runs -1.5 to +1.5 and does exactly nothing at 0. Positive is smooth, hiss-like variation,
        // negative is sparse jumps, crackle-like. At 1 the drive moves by about 8% RMS, or jumps 45%.
        void setNoiseInfluence(double n) noexcept { influenceTarget = std::max(-1.5, std::min(1.5, n)); }

        // The drive multiplier in use right now, 1 when the influence is off.
        double driveScaleNow() const noexcept { return driveScale; }

        // Tests only: turn the 2x oversampling off to hear what it prevents.
        void setOversampling(bool on) noexcept { oversampling = on; }

        void processStereo(float& left, float& right) noexcept
        {
            const double level = follower.process(std::max(std::abs(left), std::abs(right)));

            if (counter == 0)
            {
                controlStep(level);
                counter = ageControlInterval;
            }

            --counter;
            soften += softenStep;

            const double inL = static_cast<double>(left) * soften;
            const double inR = static_cast<double>(right) * soften;

            const double satL = saturate(0, inL);
            const double satR = saturate(1, inR);

            double l = shelf[0].process(lowpass[0].process(blockDc(0, satL)));
            double r = shelf[1].process(lowpass[1].process(blockDc(1, satR)));

            // Mid/side width.
            const double mid = 0.5 * (l + r);
            const double side = 0.5 * (l - r) * width;

            left = static_cast<float>(mid + side);
            right = static_cast<float>(mid - side);
        }

        const AgeSettings& currentSettings() const noexcept { return settings; }

    private:
        void restart(std::uint64_t seed) noexcept
        {
            rng.reseed(seed ^ 0x2545F4914F6CDD1Dull);
            driveWalk.reset();
            driveSpike = 0.0;
            driveScale = 1.0;
            influenceSmoothed = influenceTarget;
            counter = 0;
            smoothedKnob = targetKnob;
            soften = 1.0;
            softenStep = 0.0;
            width = 1.0;
            follower.reset();
            history.fill(0.0);
            historyIndex = 0;

            for (auto& b : lowpass) b.reset();
            for (auto& b : shelf) b.reset();
            for (auto& h : halfBand) h.reset();

            dcX1 = { 0.0, 0.0 };
            dcY1 = { 0.0, 0.0 };

            settings = ageMapping(smoothedKnob);
            updateFilters();
            width = settings.width;
        }

        void updateFilters() noexcept
        {
            for (auto& b : lowpass)
                b.setLowpass(settings.lowpassHz, fs);

            for (auto& b : shelf)
                b.setLowShelf(ageShelfHz, fs, settings.shelfDb);
        }

        void controlStep(double level) noexcept
        {
            smoothedKnob += knobCoef * (targetKnob - smoothedKnob);
            settings = ageMapping(smoothedKnob);
            updateFilters();
            width = settings.width;

            // Level now against level about 10 ms ago. A steady signal gives 0,
            // a rising one gives up to 1.
            const double old = history[static_cast<size_t>(historyIndex)];
            history[static_cast<size_t>(historyIndex)] = level;
            historyIndex = (historyIndex + 1) % historyLength;

            // The deadband keeps the ripple of a steady bass note from modulating the
            // gain, which would add distortion.
            const double ratio = (level - old) / (level + ageSoftenFloor);
            const double rise = std::max(0.0, std::min(1.0, (ratio - ageSoftenDeadband) / (1.0 - ageSoftenDeadband)));
            const double target = std::pow(10.0, -settings.softenDb * rise / 20.0);

            softenStep = (target - soften) / static_cast<double>(ageControlInterval);

            // Influence: noise on the drive. Nothing is drawn from the generator unless it is on.
            influenceSmoothed += knobCoef * (influenceTarget - influenceSmoothed);

            if (std::abs(influenceSmoothed) > 1.0e-6)
            {
                const double mag = std::abs(influenceSmoothed);
                const double stepSeconds = static_cast<double>(ageControlInterval) / fs;

                if (influenceSmoothed > 0.0)
                {
                    driveWalk.setCornerHz(6.0, stepSeconds);
                    driveScale = std::max(0.2, 1.0 + 0.08 * mag * driveWalk.step(rng));
                }
                else
                {
                    if (PoissonEvents::step(rng, PoissonEvents::probability(5.0 * mag, stepSeconds)))
                        driveSpike += 0.45 * mag;

                    driveSpike *= std::exp(-stepSeconds / 0.025);
                    driveScale = 1.0 + driveSpike;
                }
            }
            else
            {
                driveSpike = 0.0;
                driveScale = 1.0;
            }
        }

        double saturate(size_t channel, double x) noexcept
        {
            if (! oversampling)
                return ageShape(x, settings.drive * driveScale, settings.asymmetry);

            double even, odd;
            halfBand[channel].up(x, even, odd);

            even = ageShape(even, settings.drive * driveScale, settings.asymmetry);
            odd = ageShape(odd, settings.drive * driveScale, settings.asymmetry);

            return halfBand[channel].down(even, odd);
        }

        double blockDc(size_t channel, double x) noexcept
        {
            const double y = x - dcX1[channel] + dcCoef * dcY1[channel];
            dcX1[channel] = x;
            dcY1[channel] = y;
            return y;
        }

        double fs = 48000.0;
        double knobCoef = 0.01;
        double dcCoef = 0.999;
        double targetKnob = 0.0;
        double smoothedKnob = 0.0;
        int counter = 0;
        bool oversampling = true;

        Rng rng;
        OrnsteinUhlenbeck driveWalk;
        double influenceTarget = 0.0, influenceSmoothed = 0.0, driveSpike = 0.0, driveScale = 1.0;

        AgeSettings settings = ageMapping(0.0);
        double width = 1.0;
        double soften = 1.0;
        double softenStep = 0.0;

        EnvelopeFollower follower;
        std::array<double, 64> history {};
        int historyLength = 16;
        int historyIndex = 0;

        std::array<Biquad, 2> lowpass, shelf;
        std::array<HalfBand, 2> halfBand;
        std::array<double, 2> dcX1 { 0.0, 0.0 }, dcY1 { 0.0, 0.0 };
    };
}
