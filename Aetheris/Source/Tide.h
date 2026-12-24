#pragma once

// The tidal engine: Ebb, Rise, Crest, Flow as one smooth energy curve. It carries no audio.
// Output is a signed swing from -depth (ebb) to +depth (crest). Standard library only.

#include "OrganicMod.h"
#include "Travel.h"

namespace aetheris
{
    class Tide
    {
    public:
        enum Stage { Rise = 0, Crest, Flow, Ebb };
        static constexpr int controlStep = 32;

        void prepare(double newSampleRate)
        {
            sr = newSampleRate;
            attack = 1.0 - std::exp(-1.0 / (0.5 * sr));
            release = 1.0 - std::exp(-1.0 / (2.0 * sr));
        }

        // Starts at the beginning of a Rise, on the middle cycle length.
        void reset(std::uint64_t seed, double knob)
        {
            rng.reseed(seed ^ 0x71DE5EEDu);
            stage = Rise;
            cycle = 1;
            progress = 0.0;
            loud = 0.0;
            counter = 0;
            smoothedKnob = target = knob;
            startStage();
            value = -depth() * ebbScale();
        }

        void setTide(double knob) noexcept { target = knob; }

        // Returns the current swing. Loud input shortens a Rise by up to 25%.
        double process(float inL, float inR) noexcept
        {
            const double power = 0.5 * (static_cast<double>(inL) * inL + static_cast<double>(inR) * inR);
            loud += (power > loud ? attack : release) * (power - loud);

            if (counter == 0)
                advance();
            counter = (counter + 1) % controlStep;
            return value;
        }

        double depth() const noexcept { return curve(0.15, 0.45, 0.8, 0.9); }
        // The ebb is half as deep at 12 o'clock, and full depth at both ends of the knob.
        double ebbScale() const noexcept { return 0.5 + 0.5 * std::min(1.0, std::abs(signedTravel(smoothedKnob))); }
        double current() const noexcept { return value; }
        double speed() const noexcept { return curve(0.7, 1.0, 1.4, 1.5); }
        double energy() const noexcept
        {
            const double s = 0.5 - 0.5 * std::cos(3.14159265358979323846 * std::min(1.0, progress));
            return stage == Rise ? s : stage == Crest ? 1.0 : stage == Flow ? 1.0 - s : 0.0;
        }

        Stage currentStage() const noexcept { return stage; }
        double stageSeconds() const noexcept { return seconds; }        // at speed 1
        double cycleSeconds() const noexcept { return cycles[cycle]; }  // mean for this cycle
        void setTimeScale(double s) noexcept { timeScale = s; }         // tests only

    private:
        static constexpr double cycles[3] = { 44.0, 62.0, 80.0 };

        // 7, 12, 5 o'clock and the end of the knob.
        double curve(double left, double centre, double right, double end) const noexcept
        {
            const double e = signedTravel(smoothedKnob);
            if (e < 0.0) return centre + std::min(1.0, -e) * (left - centre);
            if (e <= 1.0) return centre + e * (right - centre);
            return right + (e - 1.0) * 4.0 * (end - right);
        }

        void startStage() noexcept
        {
            static constexpr double mean[4] = { 18.0, 8.0, 24.0, 12.0 };   // Rise, Crest, Flow, Ebb
            seconds = mean[stage] * (cycles[cycle] / 62.0) * (1.0 + 0.35 * (2.0 * rng.uniform() - 1.0));
        }

        void advance() noexcept
        {
            const double dt = controlStep / sr;
            smoothedKnob += (1.0 - std::exp(-dt / 0.05)) * (target - smoothedKnob);

            double rate = speed() * timeScale;
            if (stage == Rise)
            {
                // Nothing below -30 dBFS, the full effect at -10 dBFS.
                const double db = 10.0 * std::log10(loud + 1.0e-12);
                rate *= 1.0 + std::min(1.0, std::max(0.0, (db + 30.0) / 20.0)) / 3.0;
            }

            progress += dt * rate / seconds;
            if (progress >= 1.0)
            {
                progress = 0.0;
                stage = static_cast<Stage>((stage + 1) % 4);
                if (stage == Rise)      // drift to a neighbouring cycle length, or stay
                    cycle = std::min(2, std::max(0, cycle + static_cast<int>(rng.next() % 3) - 1));
                startStage();
            }

            double wanted = depth() * (2.0 * energy() - 1.0);
            if (wanted < 0.0) wanted *= ebbScale();
            value += (1.0 - std::exp(-dt / 0.2)) * (wanted - value);
        }

        double sr = 48000.0, target = 0.5, smoothedKnob = 0.5, progress = 0.0, seconds = 18.0;
        double value = 0.0, loud = 0.0, attack = 0.0, release = 0.0, timeScale = 1.0;
        int counter = 0, cycle = 1;
        Stage stage = Rise;
        Rng rng;
    };
}
