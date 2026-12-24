#pragma once

// FRAGMENTS: now and then a tiny slice of the recent sound repeats a few times, through a band-pass placed
// somewhere between 300 Hz and 8 kHz. Random timing, never tempo based. Off and silent at 0%.

#include "DspCommon.h"
#include "Luminance.h"

namespace aetheris
{
    class Fragments
    {
    public:
        void prepare(double newSampleRate)
        {
            sr = newSampleRate;
            ring.assign(static_cast<size_t>(2.0 * sr), 0.0f);
            slice.assign(static_cast<size_t>(0.121 * sr) + 1, 0.0f);
            fade = static_cast<int>(0.003 * sr);
            hold = static_cast<float>(std::exp(-1.0 / (1.0 * sr)));
            gate = static_cast<float>(std::exp(-1.0 / (0.05 * sr)));
        }

        void reset(std::uint64_t seed, double amount)
        {
            rng.reseed(seed ^ 0x3F6A71B5u);
            target = amount;
            std::fill(ring.begin(), ring.end(), 0.0f);
            write = 0;
            recent = present = 0.0f;
            length = position = repeats = 0;
            idle = progress = 0.0;
            draw();
            count = 0;
        }

        void setAmount(double amount) noexcept { target = amount; }

        // Average events per second and peak level against the input, at a knob setting.
        static double rateFor(double a) noexcept
        {
            return a <= 0.25 ? a * 0.4 : a <= 0.5 ? 0.1 + (a - 0.25) * 0.6 : 0.25 + (a - 0.5) * 1.1;
        }
        static double levelDbFor(double a) noexcept { return a <= 0.5 ? -24.0 + 24.0 * a : -12.0 + 12.0 * (a - 0.5); }

        // swing is the tide, which makes events up to half as rare or half as frequent again.
        void process(const float in[2], double swing, float out[2]) noexcept
        {
            out[0] = out[1] = 0.0f;
            const float mono = 0.5f * (in[0] + in[1]);
            ring[write] = mono;
            if (++write == ring.size()) write = 0;
            recent = std::max(std::abs(mono), recent * hold);      // how loud the input has been lately
            present = std::max(std::abs(mono), present * gate);    // is it playing now

            if (target <= 0.0) { repeats = 0; return; }

            if (repeats == 0)
            {
                idle += 1.0 / sr;
                const double scale = 1.0 + 0.5 * std::min(1.0, std::max(-1.0, swing));
                const double mean = std::max(0.1, 1.0 / rateFor(target) - 0.45);
                progress += scale / (mean * sr);

                if (idle >= 0.25 && progress >= wanted && present > 1.0e-3f)
                    start();
                return;
            }

            const int edge = std::min(position, length - 1 - position);
            const float window = edge >= fade ? 1.0f
                               : 0.5f - 0.5f * std::cos(3.14159265f * static_cast<float>(edge) / static_cast<float>(fade));
            const float y = window * slice[static_cast<size_t>(position)];
            out[0] = y * left;
            out[1] = y * right;

            if (++position == length)
            {
                position = 0;
                if (--repeats == 0) { idle = progress = 0.0; draw(); }
            }
        }

        long events() const noexcept { return count; }

    private:
        void draw() noexcept { wanted = -std::log(1.0 - rng.uniform()); }

        void start() noexcept
        {
            length = static_cast<int>(0.015 * std::pow(8.0, rng.uniform()) * sr);       // 15 to 120 ms
            const size_t size = ring.size();

            // Of four places in the last second, take the loudest, so an event is not spent on a gap.
            size_t best = 0;
            double most = -1.0;
            for (int tries = 0; tries < 4; ++tries)
            {
                const size_t back = static_cast<size_t>(length) + static_cast<size_t>(rng.uniform() * sr);
                const size_t from = (write + size - back) % size;
                double power = 0.0;
                for (int i = 0; i < length; i += 8)
                {
                    const double v = ring[(from + static_cast<size_t>(i)) % size];
                    power += v * v;
                }
                if (power > most) { most = power; best = from; }
            }

            BandPass band;
            band.set(300.0 * std::pow(8000.0 / 300.0, rng.uniform()), 2.0, sr);
            float peak = 0.0f;
            for (int i = 0; i < length; ++i)
            {
                slice[static_cast<size_t>(i)] = band.process(ring[(best + static_cast<size_t>(i)) % size]);
                peak = std::max(peak, std::abs(slice[static_cast<size_t>(i)]));
            }

            const float gain = peak > 1.0e-6f
                             ? std::min(16.0f, recent * static_cast<float>(std::pow(10.0, levelDbFor(target) / 20.0)) / peak) : 0.0f;
            for (int i = 0; i < length; ++i)
                slice[static_cast<size_t>(i)] *= gain;

            const float pan = static_cast<float>(1.4 * rng.uniform() - 0.7);
            left = 1.0f - std::max(0.0f, pan);
            right = 1.0f + std::min(0.0f, pan);
            position = 0;
            repeats = 2 + static_cast<int>(rng.next() % 5);
            ++count;
        }

        double sr = 48000.0, target = 0.0, idle = 0.0, progress = 0.0, wanted = 1.0;
        std::vector<float> ring, slice;
        size_t write = 0;
        int fade = 144, length = 0, position = 0, repeats = 0;
        long count = 0;
        float recent = 0, present = 0, hold = 0.999f, gate = 0.999f, left = 1, right = 1;
        Rng rng;
    };
}
