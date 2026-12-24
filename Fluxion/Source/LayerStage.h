#pragma once

// The processing that a capture layer (Loop, Hold) puts its playback through: CHARACTER's analogue side and
// DIFFUSE. It is the same chain the delay's feedback path uses, without the gain stages: low-pass, analogue
// saturation (with a DC blocker), then the two-band diffuser. One stage per channel.
//
// A layer switches it on only when something is turned (CHARACTER to the right or DIFFUSE off centre). With the
// stage off the layer plays its recording untouched.
//
// This file uses only the C++ standard library.

#include "Chains.h"
#include "Delay.h"
#include "Diffuse.h"

namespace fluxion
{
    class LayerStage
    {
    public:
        void prepare(double newSampleRate)
        {
            sampleRate = newSampleRate;

            for (int c = 0; c < 2; ++c)
            {
                lowPass[c].setCutoff(1.0e9, sampleRate);
                dcBlocker[c].setCutoff(15.0, sampleRate);
                diffuse[c].prepare(sampleRate);
            }
        }

        // The stage's fixed latency in samples (the diffusers).
        long latency() const noexcept { return static_cast<long>(DiffuseStage::latencySamples(sampleRate)); }

        void reset() noexcept
        {
            for (int c = 0; c < 2; ++c)
            {
                lowPass[c].reset();
                analogue[c].reset();
                dcBlocker[c].reset();
                diffuse[c].reset();
            }
        }

        // Is anything turned? a is CHARACTER to the right, 0 to 1. d is DIFFUSE, -1 to +1.
        static bool wanted(double a, double d) noexcept { return a > 1.0e-6 || std::abs(d) > 1.0e-6; }

        void setParameters(double a, double d) noexcept
        {
            // The low-pass opens from nothing, and the saturation comes in.
            const double lowPassHz = a > 0.0 ? 32000.0 * std::pow(4500.0 / 32000.0, a) : 1.0e9;
            const double drive = analogueDrive * a;

            for (int c = 0; c < 2; ++c)
            {
                lowPass[c].setCutoff(lowPassHz, sampleRate);
                analogue[c].set(drive, analogueAsymmetry * a);
                diffuse[c].set(d);
            }
        }

        float process(int channel, float x) noexcept
        {
            float y = lowPass[channel].process(x);

            if (analogue[channel].active)
                y = dcBlocker[channel].process(analogue[channel].process(y));

            return diffuse[channel].process(y);
        }

    private:
        double sampleRate = 48000.0;
        OnePole lowPass[2];
        AnalogueStage analogue[2];
        DcBlocker dcBlocker[2];
        DiffuseStage diffuse[2];
    };
}
