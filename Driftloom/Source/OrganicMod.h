#pragma once

// Driftloom's organic motion toolkit. The suite manifesto asks Driftloom to
// prove these parts before the other instruments reuse them.
//
// Everything here uses only the C++ standard library, takes its time
// constants in seconds, and takes a seed, so results repeat exactly.
//
// Built so far: Rng, OrnsteinUhlenbeck, BoundedWalk, MultiTimescale,
// EnvelopeFollower, PoissonEvents. Asymmetric slew (Pace) is added when
// that module is built.

#include <array>
#include <cmath>
#include <cstdint>

namespace driftloom
{
    //==========================================================================
    // SplitMix64 generator. Small, fast, repeatable for a given seed.
    class Rng
    {
    public:
        explicit Rng(std::uint64_t seed = 1) noexcept { reseed(seed); }

        void reseed(std::uint64_t seed) noexcept
        {
            state = seed ^ 0xD1B54A32D192ED03ull;
            haveSpare = false;
            next();
        }

        std::uint64_t next() noexcept
        {
            state += 0x9E3779B97F4A7C15ull;

            std::uint64_t z = state;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;

            return z ^ (z >> 31);
        }

        // 0 up to (not including) 1.
        double uniform() noexcept
        {
            return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0);
        }

        // Standard normal (mean 0, standard deviation 1), Box-Muller.
        double gaussian() noexcept
        {
            if (haveSpare)
            {
                haveSpare = false;
                return spare;
            }

            double u1 = uniform();

            if (u1 < 1.0e-300)
                u1 = 1.0e-300;

            const double u2 = uniform();
            const double radius = std::sqrt(-2.0 * std::log(u1));
            const double angle = 6.283185307179586 * u2;

            spare = radius * std::sin(angle);
            haveSpare = true;

            return radius * std::cos(angle);
        }

    private:
        std::uint64_t state = 1;
        double spare = 0.0;
        bool haveSpare = false;
    };

    //==========================================================================
    // Mean-reverting random signal with a standard deviation of 1 and no
    // repeating cycle. Its power sits below the corner frequency and falls
    // away above it. The update is exact, so the statistics do not depend on
    // how often step() is called.
    class OrnsteinUhlenbeck
    {
    public:
        void setCornerHz(double hz, double stepSeconds) noexcept
        {
            setTimeConstant(1.0 / (6.283185307179586 * hz), stepSeconds);
        }

        void setTimeConstant(double seconds, double stepSeconds) noexcept
        {
            decay = std::exp(-stepSeconds / seconds);
            drive = std::sqrt(1.0 - decay * decay);
        }

        double step(Rng& rng) noexcept
        {
            value = decay * value + drive * rng.gaussian();
            return value;
        }

        void reset(double v = 0.0) noexcept { value = v; }
        double current() const noexcept { return value; }

    private:
        double value = 0.0;
        double decay = 0.0;
        double drive = 1.0;
    };

    //==========================================================================
    // For movement that is a position, such as a delay time, not a speed. An OU signal is rough:
    // its steps are random at every update, so its slope is too, and as a delay that would be noise
    // in the pitch. This follows it with one more one-pole at the same corner, which makes the
    // movement smooth, and scales it back to a standard deviation of 1.
    class SmoothWalk
    {
    public:
        void setCornerHz(double hz, double stepSeconds) noexcept
        {
            walk.setCornerHz(hz, stepSeconds);
            coef = 1.0 - std::exp(-6.283185307179586 * hz * stepSeconds);
        }

        double step(Rng& rng) noexcept
        {
            smoothed += coef * (walk.step(rng) - smoothed);
            return smoothed * 1.4142135623730951;
        }

        void reset() noexcept
        {
            walk.reset();
            smoothed = 0.0;
        }

    private:
        OrnsteinUhlenbeck walk;
        double smoothed = 0.0;
        double coef = 0.1;
    };

    //==========================================================================
    // Soft limit with a hard bound. Linear near zero with gain 1.
    inline double softBound(double x, double bound) noexcept
    {
        return bound * std::tanh(x / bound);
    }

    // A random walk that wanders and cannot run away. The output never
    // reaches +/- bound. For small values it is the OU signal scaled to
    // `depth` standard deviations.
    class BoundedWalk
    {
    public:
        void setup(double cornerHz, double stepSeconds,
                   double depthStd, double bound) noexcept
        {
            walk.setCornerHz(cornerHz, stepSeconds);
            depth = depthStd;
            limit = bound;
        }

        double step(Rng& rng) noexcept
        {
            return softBound(depth * walk.step(rng), limit);
        }

        void reset(double v = 0.0) noexcept { walk.reset(v); }

    private:
        OrnsteinUhlenbeck walk;
        double depth = 1.0;
        double limit = 1.0;
    };

    //==========================================================================
    // Several OU signals at different timescales, each with its own weight.
    template <int N>
    class MultiTimescale
    {
    public:
        void setCornerHz(int index, double hz, double stepSeconds) noexcept
        {
            walks[static_cast<size_t>(index)].setCornerHz(hz, stepSeconds);
        }

        void setWeight(int index, double weight) noexcept
        {
            weights[static_cast<size_t>(index)] = weight;
        }

        double step(Rng& rng) noexcept
        {
            double sum = 0.0;

            for (size_t i = 0; i < static_cast<size_t>(N); ++i)
                sum += weights[i] * walks[i].step(rng);

            return sum;
        }

        void reset() noexcept
        {
            for (auto& w : walks)
                w.reset();
        }

    private:
        std::array<OrnsteinUhlenbeck, static_cast<size_t>(N)> walks {};
        std::array<double, static_cast<size_t>(N)> weights {};
    };

    //==========================================================================
    // Random events at an average rate, with no pattern: the gaps between them
    // are exponentially distributed. Call step() once per sample with the
    // probability from probability(), which you only need to recompute when
    // the rate changes.
    class PoissonEvents
    {
    public:
        static double probability(double eventsPerSecond, double stepSeconds) noexcept
        {
            return 1.0 - std::exp(-eventsPerSecond * stepSeconds);
        }

        static bool step(Rng& rng, double probabilityPerStep) noexcept
        {
            return rng.uniform() < probabilityPerStep;
        }
    };

    //==========================================================================
    // Follows its input, rising with one time constant and falling with
    // another. Rising slowly and falling quickly makes movement arrive late;
    // the other way round makes it eager. A one-sided slew of a signal that
    // averages zero no longer averages zero, so a slow running mean can be
    // taken off (setMeanTime) to put the average back.
    class AsymmetricSlew
    {
    public:
        void setTimes(double attackSeconds, double releaseSeconds, double stepSeconds) noexcept
        {
            attackCoef = coefficient(attackSeconds, stepSeconds);
            releaseCoef = coefficient(releaseSeconds, stepSeconds);
        }

        // 0 turns the mean removal off.
        void setMeanTime(double seconds, double stepSeconds) noexcept
        {
            meanCoef = seconds > 0.0 ? 1.0 - std::exp(-stepSeconds / seconds) : 0.0;
        }

        double process(double x) noexcept
        {
            value += (x > value ? attackCoef : releaseCoef) * (x - value);
            mean += meanCoef * (value - mean);

            return value - mean;
        }

        // Start from x, so that switching the slew on does not make a jump.
        void follow(double x) noexcept
        {
            value = x;
            mean = 0.0;
        }

        void reset() noexcept { follow(0.0); }

    private:
        static double coefficient(double seconds, double stepSeconds) noexcept
        {
            return seconds <= 0.0 ? 1.0 : 1.0 - std::exp(-stepSeconds / seconds);
        }

        double value = 0.0;
        double mean = 0.0;
        double attackCoef = 1.0;
        double releaseCoef = 1.0;
        double meanCoef = 0.0;
    };

    //==========================================================================
    // Audio-responsive source: follows the level of a signal with separate
    // attack and release times (seconds).
    class EnvelopeFollower
    {
    public:
        void prepare(double sampleRate, double attackSeconds,
                     double releaseSeconds) noexcept
        {
            attackCoef = 1.0 - std::exp(-1.0 / (attackSeconds * sampleRate));
            releaseCoef = 1.0 - std::exp(-1.0 / (releaseSeconds * sampleRate));
        }

        double process(double x) noexcept
        {
            const double level = std::abs(x);
            value += (level > value ? attackCoef : releaseCoef) * (level - value);

            return value;
        }

        void reset() noexcept { value = 0.0; }
        double current() const noexcept { return value; }

    private:
        double value = 0.0;
        double attackCoef = 0.0;
        double releaseCoef = 0.0;
    };
}
