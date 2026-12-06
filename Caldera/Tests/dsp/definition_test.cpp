// How far each knob takes the sound from Simmer, measured the same way for every knob, so Mass and Heat
// can be shaped to sculpt as clearly as Pressure does. Not a pass or fail test of a design: it prints a
// table. Run it before and after changing a knob's character.
//
// Signals: pink noise at -18 dBFS RMS, and a short "mix" of kicks, hats, a saw bass and a chord.
// Every output has the makeup gain applied, so levels are matched and what remains is character.
//
// Metrics, each against the same signal through Simmer (all three knobs at 12 o'clock):
//   spectral   mean absolute difference of the one-third-octave band levels of the whole signal, 63 Hz to 12.5 kHz
//   texture    root mean square difference of the log magnitude spectrum, frame by frame, 100 Hz to 12 kHz
//              (phase is ignored, so the crossovers' allpass rotation does not count)
//   crest      change in crest factor, in dB

#include "../../Source/Heat.h"
#include "../../Source/Makeup.h"
#include "../../Source/Mass.h"
#include "../../Source/OrganicMod.h"
#include "../../Source/Pressure.h"

#include <complex>
#include <cstdio>
#include <vector>

using namespace caldera;

static const double kPi = 3.14159265358979323846;
static const double fs = 48000.0;

static double knobFor(double p) { return 0.5 * (p + 1.0); }
static double toDb(double r) { return 20.0 * std::log10(std::max(r, 1e-15)); }

static std::vector<double> render(double massKnob, double pressureKnob, double heatKnob, const std::vector<double>& in)
{
    MassEngine mass;
    PressureEngine pressure;
    HeatEngine heat;
    mass.prepare(fs); pressure.prepare(fs); heat.prepare(fs);
    mass.setSeed(7); heat.setSeed(7);
    mass.setControls(massMapping(massKnob));
    const PressureControls pc = pressureMapping(pressureKnob);
    pressure.setControls(pc);
    heat.setControls(heatMapping(heatKnob));
    const double makeup = std::pow(10.0, makeupDb(pressureKnob, heatKnob, massKnob) / 20.0);

    std::vector<double> y(in.size());

    for (size_t i = 0; i < in.size(); ++i)
    {
        float l = static_cast<float>(in[i]), r = l;
        mass.processStereo(l, r);
        pressure.processStereo(l, r);
        heat.beginSample();
        y[i] = heat.process(0, static_cast<double>(l), pc.shaper) * makeup;
    }

    return y;
}

static void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();

    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }

    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * kPi / static_cast<double>(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));

        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1.0);

            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

struct Spectra { std::vector<std::vector<double>> frames; std::vector<double> mean; };   // magnitude squared per bin

static Spectra analyse(const std::vector<double>& x, size_t from)
{
    const size_t n = 4096, hop = 2048;
    Spectra s;
    s.mean.assign(n / 2, 0.0);
    size_t count = 0;

    for (size_t start = from; start + n <= x.size(); start += hop)
    {
        std::vector<std::complex<double>> a(n);

        for (size_t i = 0; i < n; ++i)
            a[i] = x[start + i] * (0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n)));

        fft(a);
        std::vector<double> mag(n / 2);

        for (size_t k = 0; k < n / 2; ++k)
        {
            mag[k] = std::norm(a[k]);
            s.mean[k] += mag[k];
        }

        s.frames.push_back(std::move(mag));
        ++count;
    }

    for (auto& m : s.mean) m /= static_cast<double>(count);
    return s;
}

static double bandLevelDb(const std::vector<double>& mean, double centre)
{
    const double lo = centre / std::pow(2.0, 1.0 / 6.0), hi = centre * std::pow(2.0, 1.0 / 6.0);
    double sum = 0;

    for (size_t k = 1; k < mean.size(); ++k)
    {
        const double f = static_cast<double>(k) * fs / 4096.0;
        if (f >= lo && f < hi) sum += mean[k];
    }

    return 10.0 * std::log10(std::max(sum, 1e-30));
}

static double crestDb(const std::vector<double>& x, size_t from)
{
    double peak = 0, sq = 0;

    for (size_t i = from; i < x.size(); ++i) { peak = std::max(peak, std::abs(x[i])); sq += x[i] * x[i]; }

    return toDb(peak / std::sqrt(sq / static_cast<double>(x.size() - from)));
}

static std::vector<double> pink(size_t n, double rms)
{
    Rng rng; rng.reseed(5);
    std::vector<double> x(n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, sq = 0;

    for (size_t i = 0; i < n; ++i)
    {
        const double w = rng.gaussian();
        b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.969 * b2 + w * 0.153852;
        b3 = 0.8665 * b3 + w * 0.3104856; b4 = 0.55 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.016898;
        x[i] = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362; b6 = w * 0.115926; sq += x[i] * x[i];
    }

    for (auto& v : x) v *= rms / std::sqrt(sq / static_cast<double>(n));
    return x;
}

// A simple mix: kicks twice a second, hats four times a second, a saw bass and a chord.
static std::vector<double> mix(size_t n)
{
    Rng rng; rng.reseed(11);
    std::vector<double> x(n, 0.0);
    double hat = 0, hatLp = 0;

    for (size_t i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(i) / fs;
        const double kt = std::fmod(t, 0.5), ht = std::fmod(t + 0.25, 0.5);
        const double f = 40.0 + 90.0 * std::exp(-kt * 30.0);
        static double ph = 0; ph += 2.0 * kPi * f / fs;
        double v = 0.55 * std::exp(-kt * 9.0) * std::sin(ph);

        const double noise = rng.gaussian();
        hatLp += 0.4 * (noise - hatLp);
        hat = noise - hatLp;
        v += 0.12 * std::exp(-ht * 45.0) * hat;

        const double saw = 2.0 * (std::fmod(55.0 * t, 1.0)) - 1.0;
        v += 0.14 * saw * (0.6 + 0.4 * std::sin(2.0 * kPi * 0.5 * t));
        v += 0.04 * (std::sin(2.0 * kPi * 220.0 * t) + std::sin(2.0 * kPi * 277.2 * t) + std::sin(2.0 * kPi * 329.6 * t) + std::sin(2.0 * kPi * 440.0 * t));
        x[i] = v;
    }

    double peak = 0;
    for (double v : x) peak = std::max(peak, std::abs(v));
    for (auto& v : x) v *= 0.5 / peak;                     // peak at -6 dBFS
    return x;
}

struct Score { double spectral, texture, crest; };

static Score compare(const std::vector<double>& base, std::vector<double> y)
{
    const size_t from = 2 * static_cast<size_t>(fs);

    // Match the level to the base, so the makeup table does not matter and only character is measured.
    double sb = 0, sy = 0;

    for (size_t i = from; i < base.size(); ++i) { sb += base[i] * base[i]; sy += y[i] * y[i]; }

    const double scale = std::sqrt(sb / std::max(sy, 1e-30));

    for (auto& v : y) v *= scale;

    const Spectra a = analyse(base, from), b = analyse(y, from);

    double spectral = 0;
    int bands = 0;

    for (double c = 63.0; c < 12600.0; c *= std::pow(2.0, 1.0 / 3.0))
    {
        spectral += std::abs(bandLevelDb(b.mean, c) - bandLevelDb(a.mean, c));
        ++bands;
    }

    double texture = 0;
    size_t cells = 0;
    const size_t k0 = static_cast<size_t>(100.0 * 4096.0 / fs), k1 = static_cast<size_t>(12000.0 * 4096.0 / fs);

    for (size_t f = 0; f < a.frames.size(); ++f)
        for (size_t k = k0; k < k1; ++k)
        {
            const double d = 10.0 * std::log10(std::max(b.frames[f][k], 1e-30) / std::max(a.frames[f][k], 1e-30));
            texture += d * d;
            ++cells;
        }

    return { spectral / bands, std::sqrt(texture / static_cast<double>(cells)), crestDb(y, from) - crestDb(base, from) };
}

int main(int argc, char** argv)
{
    const size_t n = 14 * static_cast<size_t>(fs);
    const std::vector<double> sigs[2] = { pink(n, std::pow(10.0, -18.0 / 20.0)), mix(n) };
    const char* names[2] = { "pink noise", "mix" };
    std::vector<double> base[2] = { render(0.5, 0.5, 0.5, sigs[0]), render(0.5, 0.5, 0.5, sigs[1]) };

    std::printf("Distance from Simmer, level matched. spectral dB / texture dB / crest dB\n");

    for (const char* knob : { "PRESSURE", "HEAT", "MASS" })
    {
        if (argc > 1 && knob[0] != argv[1][0])
            continue;

        for (double p : { -1.0, -0.8, -0.6, 0.6, 0.8, 1.0 })
        {
            const double k = knobFor(p);
            std::printf("%-8s %+.1f :", knob, p);

            for (int s = 0; s < 2; ++s)
            {
                const auto y = knob[0] == 'P' ? render(0.5, k, 0.5, sigs[s]) : (knob[0] == 'H' ? render(0.5, 0.5, k, sigs[s]) : render(k, 0.5, 0.5, sigs[s]));
                const Score sc = compare(base[s], y);
                std::printf("  %s %5.2f / %5.2f / %+5.2f", names[s], sc.spectral, sc.texture, sc.crest);
            }

            std::printf("\n");
        }
    }

    return 0;
}
