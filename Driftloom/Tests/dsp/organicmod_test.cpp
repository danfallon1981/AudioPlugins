#include "../../Source/OrganicMod.h"
#include <cstdio>
#include <vector>

using namespace driftloom;

static int fails = 0;

static void report(const char* label, bool ok)
{
    std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

    if (! ok)
        ++fails;
}

int main()
{
    char text[256];

    // 1. Rng repeats for a seed, differs between seeds, and is standard normal.
    {
        Rng a(42), b(42), c(43);
        bool same = true, differs = false;

        for (int i = 0; i < 1000; ++i)
        {
            const auto x = a.next();
            same = same && (x == b.next());
            differs = differs || (x != c.next());
        }

        Rng g(7);
        double sum = 0, sq = 0;
        const int n = 2000000;

        for (int i = 0; i < n; ++i)
        {
            const double v = g.gaussian();
            sum += v;
            sq += v * v;
        }

        const double mean = sum / n;
        const double sd = std::sqrt(sq / n - mean * mean);

        std::snprintf(text, sizeof text,
            "1. Rng: same seed repeats %d, other seed differs %d, gaussian mean %.4f (want 0), sd %.4f (want 1)",
            same, differs, mean, sd);
        report(text, same && differs && std::abs(mean) < 0.005 && std::abs(sd - 1.0) < 0.005);
    }

    // 2. OU stationary standard deviation is 1, for different step sizes.
    {
        bool ok = true;
        double worst = 0;

        for (double dt : { 0.0007, 0.01, 0.1 })
        {
            Rng rng(5);
            OrnsteinUhlenbeck ou;
            ou.setCornerHz(0.5, dt);

            double sq = 0, sum = 0;
            const int n = 3000000;

            for (int i = 0; i < n; ++i)
            {
                const double v = ou.step(rng);

                if (i > 10000)
                {
                    sum += v;
                    sq += v * v;
                }
            }

            const double m = sum / (n - 10000);
            const double sd = std::sqrt(sq / (n - 10000) - m * m);
            worst = std::max(worst, std::abs(sd - 1.0));
            ok = ok && std::abs(sd - 1.0) < 0.05;
        }

        std::snprintf(text, sizeof text,
            "2. OU standard deviation at three step sizes: worst error %.3f (want under 0.05)", worst);
        report(text, ok);
    }

    // 3. OU autocorrelation at lag = time constant is 1/e.
    {
        const double dt = 0.001, tau = 0.5;
        Rng rng(9);
        OrnsteinUhlenbeck ou;
        ou.setTimeConstant(tau, dt);

        const int n = 4000000, lag = static_cast<int>(tau / dt);
        std::vector<double> x(static_cast<size_t>(n));

        for (auto& v : x)
            v = ou.step(rng);

        double ac = 0, var = 0;

        for (int i = 0; i + lag < n; ++i)
        {
            ac += x[static_cast<size_t>(i)] * x[static_cast<size_t>(i + lag)];
            var += x[static_cast<size_t>(i)] * x[static_cast<size_t>(i)];
        }

        const double r = ac / var;
        std::snprintf(text, sizeof text,
            "3. OU autocorrelation at one time constant: %.3f (want 0.368)", r);
        report(text, std::abs(r - std::exp(-1.0)) < 0.02);
    }

    // 4. BoundedWalk never reaches its bound, and is linear when small.
    {
        Rng rng(11);
        BoundedWalk w;
        w.setup(0.2, 0.001, 3.0, 1.0);

        double peak = 0;

        for (int i = 0; i < 5000000; ++i)
            peak = std::max(peak, std::abs(w.step(rng)));

        Rng rng2(11);
        BoundedWalk small;
        small.setup(0.2, 0.001, 0.05, 1.0);

        double sq = 0;
        const int n = 3000000;

        for (int i = 0; i < n; ++i)
        {
            const double v = small.step(rng2);
            sq += v * v;
        }

        const double sd = std::sqrt(sq / n);
        std::snprintf(text, sizeof text,
            "4. BoundedWalk at 3 sd with bound 1: peak is %.2e below the bound (want above 0); at 0.05 sd the output sd is %.4f (want 0.05)",
            1.0 - peak, sd);
        report(text, peak < 1.0 && std::abs(sd - 0.05) < 0.003);
    }

    // 5. MultiTimescale: variance adds, and every weight matters.
    {
        Rng rng(13);
        MultiTimescale<3> m;
        m.setCornerHz(0, 0.01, 0.001);
        m.setCornerHz(1, 0.7, 0.001);
        m.setCornerHz(2, 9.0, 0.001);
        m.setWeight(0, 1.0);
        m.setWeight(1, 2.0);
        m.setWeight(2, 0.5);

        double sq = 0;
        const int n = 8000000;

        for (int i = 0; i < n; ++i)
        {
            const double v = m.step(rng);
            sq += v * v;
        }

        const double sd = std::sqrt(sq / n);
        const double want = std::sqrt(1.0 + 4.0 + 0.25);
        std::snprintf(text, sizeof text,
            "5. MultiTimescale sd %.3f (want %.3f, the 0.01 Hz part converges slowly)", sd, want);
        report(text, std::abs(sd - want) / want < 0.2);
    }

    // 6. EnvelopeFollower reaches 63% in the attack time, falls to 37% in the release time.
    {
        const double fs = 48000;
        EnvelopeFollower e;
        e.prepare(fs, 0.005, 0.150);

        int up = -1;
        double v = 0;

        for (int i = 0; i < static_cast<int>(fs); ++i)
        {
            v = e.process(1.0);

            if (up < 0 && v >= 1.0 - std::exp(-1.0))
                up = i;
        }

        int down = -1;
        const double start = v;

        for (int i = 0; i < static_cast<int>(fs); ++i)
        {
            v = e.process(0.0);

            if (down < 0 && v <= start * std::exp(-1.0))
                down = i;
        }

        std::snprintf(text, sizeof text,
            "6. EnvelopeFollower: attack 63%% at %.2f ms (want 5), release 37%% at %.1f ms (want 150)",
            1000.0 * up / fs, 1000.0 * down / fs);
        report(text, std::abs(1000.0 * up / fs - 5.0) < 0.1 && std::abs(1000.0 * down / fs - 150.0) < 1.0);
    }

    // 7. Reseeding repeats the same sequence.
    {
        Rng rng(99);
        OrnsteinUhlenbeck ou;
        ou.setCornerHz(1.0, 0.001);

        std::vector<double> first;

        for (int i = 0; i < 1000; ++i)
            first.push_back(ou.step(rng));

        rng.reseed(99);
        ou.reset();

        bool same = true;

        for (int i = 0; i < 1000; ++i)
            same = same && (ou.step(rng) == first[static_cast<size_t>(i)]);

        report("7. Reseed and reset repeat the same signal exactly", same);
    }

    // 8. Poisson events: the right average rate, and exponential gaps (mean equals standard deviation).
    {
        const double dt = 1.0 / 48000.0;
        bool ok = true;
        double worstRate = 0, worstCv = 0;

        for (double rate : { 0.2, 1.5, 8.0, 40.0 })
        {
            Rng rng(21);
            const double p = PoissonEvents::probability(rate, dt);
            const long steps = static_cast<long>(48000.0 * 3000.0);   // 3000 s
            std::vector<double> gaps;
            long last = -1;

            for (long n = 0; n < steps; ++n)
            {
                if (PoissonEvents::step(rng, p))
                {
                    if (last >= 0)
                        gaps.push_back(static_cast<double>(n - last) * dt);

                    last = n;
                }
            }

            double sum = 0, sq = 0;

            for (double g : gaps)
            {
                sum += g;
                sq += g * g;
            }

            const double mean = sum / static_cast<double>(gaps.size());
            const double sd = std::sqrt(sq / static_cast<double>(gaps.size()) - mean * mean);
            const double measuredRate = 1.0 / mean;
            worstRate = std::max(worstRate, std::abs(measuredRate / rate - 1.0));
            worstCv = std::max(worstCv, std::abs(sd / mean - 1.0));
            ok = ok && std::abs(measuredRate / rate - 1.0) < 0.04 && std::abs(sd / mean - 1.0) < 0.06;
        }

        std::snprintf(text, sizeof text,
            "8. Poisson events at 0.2, 1.5, 8 and 40 per second over 3000 s: worst rate error %.1f%% (want under 4%%), worst gap spread error %.1f%% (want under 6%%)",
            worstRate * 100.0, worstCv * 100.0);
        report(text, ok);
    }

    // 9. AsymmetricSlew: rises with the attack time, falls with the release time, and the mean can be removed.
    {
        const double dt = 0.001;
        AsymmetricSlew slew;
        slew.setTimes(0.400, 0.150, dt);

        double v = 0, up = -1;

        for (int i = 0; i < 5000; ++i)
        {
            v = slew.process(1.0);

            if (up < 0 && v >= 1.0 - std::exp(-1.0))
                up = i * dt;
        }

        double down = -1;
        const double start = v;

        for (int i = 0; i < 5000; ++i)
        {
            v = slew.process(0.0);

            if (down < 0 && v <= start * std::exp(-1.0))
                down = i * dt;
        }

        // Zero-mean noise through a one-sided slew is no longer zero-mean.
        Rng rng(31);
        OrnsteinUhlenbeck ou;
        ou.setCornerHz(0.7, dt);

        AsymmetricSlew biased, fixed;
        biased.setTimes(0.400, 0.150, dt);
        fixed.setTimes(0.400, 0.150, dt);
        fixed.setMeanTime(20.0, dt);

        double sumBiased = 0, sumFixed = 0, sqFixed = 0;
        const long n = 3000000;

        for (long i = 0; i < n; ++i)
        {
            const double x = ou.step(rng);
            const double b = biased.process(x), f = fixed.process(x);

            if (i > 100000)
            {
                sumBiased += b;
                sumFixed += f;
                sqFixed += f * f;
            }
        }

        const double count = static_cast<double>(n - 100000);
        const double sd = std::sqrt(sqFixed / count);

        std::snprintf(text, sizeof text,
            "9. AsymmetricSlew: reaches 63%% in %.0f ms (want 400) and falls to 37%% in %.0f ms (want 150). Mean of a slewed zero-mean signal %.3f without mean removal, %.4f with it, against a spread of %.3f (want the removed one under 0.03 of the spread)",
            up * 1000.0, down * 1000.0, sumBiased / count, sumFixed / count, sd);
        report(text, std::abs(up - 0.400) < 0.01 && std::abs(down - 0.150) < 0.01 && std::abs(sumBiased / count) > 0.05
                     && std::abs(sumFixed / count) < 0.03 * sd);
    }

    // 10. SmoothWalk: the same size as an OU signal, but its steps are small, so its slope is gentle.
    {
        Rng a(5), b(5);
        OrnsteinUhlenbeck rough;
        SmoothWalk smooth;
        const double dt = 0.000667;
        rough.setCornerHz(0.5, dt);
        smooth.setCornerHz(0.5, dt);

        double sqRough = 0, sqSmooth = 0, stepRough = 0, stepSmooth = 0, lastR = 0, lastS = 0;
        const long n = 6000000;

        for (long i = 0; i < n; ++i)
        {
            const double r = rough.step(a), v = smooth.step(b);

            if (i > 100000)
            {
                sqRough += r * r;
                sqSmooth += v * v;
                stepRough += (r - lastR) * (r - lastR);
                stepSmooth += (v - lastS) * (v - lastS);
            }

            lastR = r;
            lastS = v;
        }

        const double count = static_cast<double>(n - 100000);
        std::snprintf(text, sizeof text,
            "10. SmoothWalk: standard deviation %.3f against %.3f for the OU signal (want within 15%% of 1), step size %.4f against %.4f (want under a tenth of it)",
            std::sqrt(sqSmooth / count), std::sqrt(sqRough / count), std::sqrt(stepSmooth / count), std::sqrt(stepRough / count));
        report(text, std::abs(std::sqrt(sqSmooth / count) - 1.0) < 0.15 && std::sqrt(stepSmooth / count) < 0.1 * std::sqrt(stepRough / count));
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
