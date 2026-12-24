#pragma once

// LUMINANCE: picks part of the incoming spectrum and animates it. Twelve bands listen for where the energy is,
// a slow random choice picks a target (highs favoured 2 to 1), and three resonators per side glide there and
// wobble, formant-like. The layer follows the source's level. At 0% it does nothing at all.

#include "DspCommon.h"
#include "OrganicMod.h"
#include "Phase.h"

namespace aetheris
{
    // State variable filter, stable while its frequency moves. Returns the band-pass, unity at the centre.
    struct BandPass
    {
        float a1 = 0, a2 = 0, a3 = 0, k = 1, s1 = 0, s2 = 0;

        void set(double hz, double q, double sr) noexcept
        {
            const double g = std::tan(3.14159265358979323846 * std::min(hz, 0.45 * sr) / sr);
            k = static_cast<float>(1.0 / q);
            a1 = static_cast<float>(1.0 / (1.0 + g * (g + 1.0 / q)));
            a2 = static_cast<float>(g) * a1;
            a3 = static_cast<float>(g) * a2;
        }

        float process(float x) noexcept
        {
            const float v3 = x - s2;
            const float v1 = a1 * s1 + a2 * v3;
            const float v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return k * v1;
        }

        void clear() noexcept { s1 = s2 = 0.0f; }
    };

    class Luminance
    {
    public:
        static constexpr int bands = 12, peaks = 3, controlStep = 32;

        void prepare(double newSampleRate)
        {
            sr = newSampleRate;
            follow = static_cast<float>(1.0 - std::exp(-1.0 / (0.05 * sr)));
            glide = static_cast<float>(1.0 - std::exp(-1.0 / (0.01 * sr)));
            rise = static_cast<float>(1.0 - std::exp(-1.0 / (0.005 * sr)));
        }

        void reset(std::uint64_t seed, double amount)
        {
            rng.reseed(seed ^ 0x1C3A9D27u);
            target = amount;
            now = static_cast<float>(amount);
            relation.reset(seed ^ 0x55u, relationTarget);
            clear();
        }

        void setAmount(double amount) noexcept { target = amount; }
        void setPhase(double dial) noexcept { relationTarget = dial; }

        void process(const float in[2], float out[2]) noexcept
        {
            out[0] = out[1] = 0.0f;
            now += glide * (static_cast<float>(target) - now);

            if (target <= 0.0 && now < 1.0e-4f)
            {
                if (running) clear();
                return;
            }
            running = true;

            if (counter == 0) update();
            counter = (counter + 1) % controlStep;

            const float mono = 0.5f * (in[0] + in[1]);
            for (int b = 0; b < bands; ++b)
            {
                const float y = listen[b].process(mono);
                energy[b] += follow * (y * y - energy[b]);
            }
            sourcePower += follow * (0.5f * (in[0] * in[0] + in[1] * in[1]) - sourcePower);

            float raw[2];
            for (int c = 0; c < 2; ++c)
            {
                raw[c] = 0.0f;
                for (int p = 0; p < peaks; ++p)
                {
                    static constexpr float weight[peaks] = { 1.0f, 0.7f, 0.5f };
                    raw[c] += weight[p] * voice[c][p].process(in[c]);
                }
            }
            layerPower += follow * (0.5f * (raw[0] * raw[0] + raw[1] * raw[1]) - layerPower);

            gain += glide * (gainTarget - gain);

            // A fast ceiling: -6 dB against the source up to 50%, rising to -2 dB at 100%.
            const float power = 0.5f * (raw[0] * raw[0] + raw[1] * raw[1]);
            fastPower += (power > fastPower ? rise : follow) * (power - fastPower);
            const float limit = std::sqrt(ceiling * sourcePower / (fastPower + 1.0e-12f));
            for (int c = 0; c < 2; ++c)
                out[c] = std::min(gain, limit) * raw[c];
        }

        double targetHz() const noexcept { return std::pow(2.0, position); }

    private:
        static double bandHz(int b) noexcept { return 150.0 * std::pow(10000.0 / 150.0, b / double(bands - 1)); }

        void clear() noexcept
        {
            for (int b = 0; b < bands; ++b) { listen[b].clear(); listen[b].set(bandHz(b), 3.0, sr); energy[b] = 0.0f; }
            for (int c = 0; c < 2; ++c)
                for (int p = 0; p < peaks; ++p) { voice[c][p].clear(); wobble[c][p].reset(); }
            sourcePower = layerPower = fastPower = gain = gainTarget = 0.0f;
            position = goal = std::log2(1500.0);
            wait = 0.3;
            seconds = 0.5;
            counter = 0;
            running = false;
        }

        void update() noexcept
        {
            const double dt = controlStep / sr;
            wait -= dt;

            if (wait <= 0.0)
            {
                // Highs (1 kHz up) two times in three when there is anything up there, otherwise the lows.
                double weights[bands], sum[2] = { 0.0, 0.0 };
                for (int b = 0; b < bands; ++b)
                {
                    weights[b] = std::sqrt(static_cast<double>(energy[b]));
                    sum[bandHz(b) >= 1000.0] += weights[b];
                }
                const bool high = sum[1] > 0.02 * (sum[0] + sum[1]) && (rng.uniform() < 2.0 / 3.0 || sum[0] <= 0.0);
                if (sum[high] > 1.0e-6)
                {
                    double pick = rng.uniform() * sum[high];
                    for (int b = 0; b < bands; ++b)
                    {
                        if ((bandHz(b) >= 1000.0) != high) continue;
                        goal = std::log2(bandHz(b));
                        if ((pick -= weights[b]) <= 0.0) break;
                    }
                }
                const double u = rng.uniform();
                wait = 0.4 + 6.6 * u * u;            // mostly quick changes, now and then a long hold
                seconds = 0.05 + 0.75 * rng.uniform();
            }

            position += (1.0 - std::exp(-dt / seconds)) * (goal - position);
            const double amount = now, q = 6.0 + 14.0 * amount;
            ceiling = static_cast<float>(std::pow(10.0, (-6.0 + 8.0 * std::max(0.0, amount - 0.5)) / 10.0));
            static constexpr double ratio[peaks] = { 1.0, 1.52, 2.41 };
            static constexpr double corner[peaks] = { 1.2, 1.9, 2.8 };
            relation.set(relationTarget);
            relation.step(dt, 2.0);

            for (int c = 0; c < 2; ++c)
                for (int p = 0; p < peaks; ++p)
                {
                    wobble[c][p].setCornerHz(corner[p] * relation.hurry() * (c == 0 ? 1.0 : 1.19), dt);
                    const double octaves = (0.3 + 0.8 * amount) * relation.mix(p + c, std::tanh(1.6 * wobble[c][p].step(rng)));
                    voice[c][p].set(std::pow(2.0, position + octaves) * ratio[p], q, sr);
                }

            // Set the layer's level against the source: -18 dB just above 0, -3 dB at 100%.
            const double wanted = std::min(1.0, amount * 8.0) * std::pow(10.0, (-18.0 + 15.0 * amount) / 20.0);
            gainTarget = static_cast<float>(std::min(8.0, wanted * std::sqrt(sourcePower / (layerPower + 1.0e-12f))));
        }

        double sr = 48000.0, target = 0.0, position = 10.55, goal = 10.55, wait = 0.3, seconds = 0.5;
        int counter = 0;
        bool running = false;
        double relationTarget = 0.25;
        Relation relation;
        Rng rng;
        BandPass listen[bands], voice[2][peaks];
        SmoothWalk wobble[2][peaks];
        float energy[bands] {}, sourcePower = 0, layerPower = 0, gain = 0, gainTarget = 0;
        float now = 0, follow = 0.01f, glide = 0.01f, rise = 0.01f, fastPower = 0, ceiling = 0.25f;
    };
}
