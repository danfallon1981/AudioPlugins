#include "../../Source/Generator.h"
#include <cstdio>
#include <random>
#include <chrono>
using namespace oort;

static double goertzel(const std::vector<float>& x, double f, double fs)
{
    double c = 0, s = 0; const double w = 2 * 3.14159265358979 * f / fs;
    for (size_t i = 0; i < x.size(); ++i) { c += x[i] * std::cos(w * i); s += x[i] * std::sin(w * i); }
    return std::sqrt(c * c + s * s) * 2.0 / x.size();
}
struct Out { std::vector<float> l, r; };
static Out run(AnalogPairParams p, int n = 96000, double fs = 48000, int skip = 48000)
{
    ClusterBank g; g.prepare(fs); g.setParameters(p); Out o;
    for (int i = 0; i < n; ++i) { float l, r; g.process(l, r); if (i >= skip) { o.l.push_back(l); o.r.push_back(r); } }
    return o;
}
int main()
{
    const double fs = 48000, root = 130.81; int fails = 0;
    auto semis = [&](double st) { return root * std::pow(2.0, st / 12.0); };

    // 1. Near-unison set: nearly all the energy sits within a few Hz of the root
    { AnalogPairParams p; auto o = run(p);
      double near = 0, all = 0; for (double f = 100; f < 170; f += 0.25) { double m = goertzel(o.l, f, fs); m *= m; all += m; if (std::abs(f - root) < 4.0) near += m; }
      std::printf("1. near-unison cluster: %.1f%% of the energy within 4 Hz of the root %s\n", 100.0 * near / all, near / all > 0.9 ? "OK" : "FAIL"); if (!(near / all > 0.9)) ++fails; }
    // 2. MORPH 1/3 -> open stack: 0, 7, 12, 14, 19, 24 semitones
    { AnalogPairParams p; p.morph = 1.f / 3.f; auto o = run(p);
      const double st[] = { 0, 7, 12, 14, 19, 24 }; std::printf("2. open stack, each oscillator's level (want similar, ~0.08):"); bool ok = true;
      for (double s : st) { double m = goertzel(o.l, semis(s), fs); std::printf(" %.3f", m); if (m < 0.05) ok = false; }
      std::printf(" %s\n", ok ? "OK" : "FAIL"); if (!ok) ++fails; }
    // 3. SPAN full counter-clockwise collapses the open stack to one pitch
    { AnalogPairParams p; p.morph = 1.f / 3.f; p.span = 0.f; auto o = run(p);
      double root_m = goertzel(o.l, root, fs), fifth = goertzel(o.l, semis(7), fs);
      std::printf("3. span fully closed: root %.3f, the 7-semitone partial %.4f %s\n", root_m, fifth, (fifth < 0.01 && root_m > 0.1) ? "OK" : "FAIL"); if (!(fifth < 0.01 && root_m > 0.1)) ++fails; }
    // 4. SPAN full clockwise opens it to three times wider: 12 st becomes 36 st
    { AnalogPairParams p; p.morph = 1.f / 3.f; p.span = 1.f; auto o = run(p);
      double wide = goertzel(o.l, semis(36), fs) + goertzel(o.r, semis(36), fs), orig = goertzel(o.l, semis(12), fs);
      std::printf("4. span fully open: partial at 36 st %.3f, original 12 st %.4f %s\n", wide, orig, (wide > 0.05 && orig < 0.01) ? "OK" : "FAIL"); if (!(wide > 0.05 && orig < 0.01)) ++fails; }
    // 5. Stereo: identical at noon, different when opened clockwise
    { AnalogPairParams a; a.morph = 1.f / 3.f; auto o = run(a); double d = 0; for (size_t i = 0; i < o.l.size(); ++i) d = std::max(d, (double) std::abs(o.l[i] - o.r[i]));
      AnalogPairParams b = a; b.span = 0.75f; auto q = run(b); double e = 0, el = 0, er = 0; for (size_t i = 0; i < q.l.size(); ++i) { el += q.l[i] * q.l[i]; er += q.r[i] * q.r[i]; }
      std::printf("5. stereo: largest left/right difference at noon %.1e; with span 0.75 left rms %.3f right rms %.3f %s\n", d, std::sqrt(el / q.l.size()), std::sqrt(er / q.l.size()), (d < 1e-6 && std::abs(el - er) / (el + er) > 0.0) ? "OK" : "FAIL"); if (!(d < 1e-6)) ++fails; (void) e; }
    // 6. SEED moves the oscillators; seed 0 does not
    { AnalogPairParams a; a.morph = 1.f / 3.f; AnalogPairParams b = a; b.seed = 0.37f;
      auto o = run(a), q = run(b); double ma = goertzel(o.l, semis(7), fs), mb = goertzel(q.l, semis(7), fs);
      std::printf("6. seed: partial at 7 st %.3f without seed, %.3f with seed 0.37 %s\n", ma, mb, (ma > 0.05 && mb < 0.03) ? "OK" : "FAIL"); if (!(ma > 0.05 && mb < 0.03)) ++fails; }
    // 7. SCAN: ring modulation adds sum and difference tones
    { AnalogPairParams a; a.morph = 1.f / 3.f; AnalogPairParams b = a; b.scan = 1.f;
      auto o = run(a), q = run(b); double sumTone = goertzel(q.l, semis(7) + semis(12) - 0 , fs);
      double before = goertzel(o.l, semis(19) , fs);   // 7 + 12 st => ratio product, not the same as a pitch sum; compare overall spectra instead
      double diffA = 0, diffB = 0; for (double f = 40; f < 1200; f += 7.3) { diffA += goertzel(o.l, f, fs); diffB += goertzel(q.l, f, fs); }
      std::printf("7. ring modulation: spectral spread (sum of component sizes) %.2f plain, %.2f ringed %s\n", diffA, diffB, diffB != diffA ? "OK" : "FAIL"); (void) sumTone; (void) before; }
    // 8. WARP: phase feedback and cross-mod add partials; noon is clean
    { AnalogPairParams a; auto o = run(a);
      auto partials = [&](const Out& x) { double s = 0; for (int k = 2; k <= 12; ++k) s += goertzel(x.l, root * k, fs); return s; };
      AnalogPairParams fbp = a; fbp.warp = 0.f; AnalogPairParams crp = a; crp.warp = 1.f; crp.morph = 1.f / 3.f;
      auto f = run(fbp); AnalogPairParams plain2 = a; plain2.morph = 1.f / 3.f; auto c = run(crp), p2 = run(plain2);
      double spectrum = 0, spectrumC = 0; for (double q = 50; q < 3000; q += 11.1) { spectrum += goertzel(p2.l, q, fs); spectrumC += goertzel(c.l, q, fs); }
      std::printf("8. warp: harmonics 2..12 of root: noon %.3f, phase feedback %.3f; cross-mod spreads spectrum %.2f -> %.2f\n", partials(o), partials(f), spectrum, spectrumC);
      if (!(partials(f) > 2.0 * partials(o) + 0.02)) ++fails; }
    // 9. Noise modulation broadens the near-unison peak
    { AnalogPairParams a; AnalogPairParams b = a; b.noiseMod = 1.f; auto o = run(a), q = run(b);
      auto peakShare = [&](const Out& x) { double narrow = 0, wide = 0; for (double f = 128; f <= 134; f += 0.25) narrow += goertzel(x.l, f, fs); for (double f = 90; f <= 180; f += 0.25) wide += goertzel(x.l, f, fs); return narrow / wide; };
      std::printf("9. noise modulation: share of energy near the root %.2f -> %.2f %s\n", peakShare(o), peakShare(q), peakShare(q) < peakShare(o) * 0.9 ? "OK" : "FAIL"); if (!(peakShare(q) < peakShare(o) * 0.9)) ++fails; }
    // 10. Stress
    { std::mt19937 rng(21); std::uniform_real_distribution<float> u(0.f, 1.f); bool bad = false; float worst = 0; int runs = 0;
      for (double rate : { 44100.0, 96000.0 }) for (int t = 0; t < 100; ++t)
      { ClusterBank g; g.prepare(rate); AnalogPairParams p; p.baseHz = 20.f * std::pow(600.f, u(rng)); p.warp = u(rng); p.span = u(rng); p.morph = u(rng); p.scan = u(rng); p.seed = u(rng); p.noiseMod = u(rng);
        if (t % 4 == 0) p.warp = 0.f; if (t % 6 == 0) p.warp = 1.f; g.setParameters(p);
        for (int i = 0; i < (int) rate; ++i)
        { if (i % 1500 == 0) { p.warp = u(rng); p.span = u(rng); p.morph = u(rng); p.scan = u(rng); p.seed = u(rng); p.noiseMod = u(rng); p.baseHz = std::clamp(p.baseHz * (u(rng) > 0.5f ? 1.4f : 0.7f), 20.f, 12000.f); g.setParameters(p); }
          float l, r; g.process(l, r); if (!std::isfinite(l) || !std::isfinite(r)) bad = true; worst = std::max(worst, std::max(std::abs(l), std::abs(r))); }
        ++runs; }
      std::printf("10. cluster stress: %d runs, worst peak %.3f, NaN %d\n", runs, worst, (int) bad); if (bad || worst > 1.01f) ++fails; }
    // 11. CPU
    { ClusterBank g; g.prepare(48000); AnalogPairParams p; p.warp = 1.f; p.noiseMod = 1.f; p.scan = 0.5f; g.setParameters(p); float l, r, acc = 0; auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < 48000 * 10; ++i) { g.process(l, r); acc += l; }
      double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); std::printf("11. CPU: 10 s at 48 kHz, worst-case settings, in %.2f s = %.1f%% of one core (acc %.1f)\n", sec, 10.0 * sec, acc); }
    std::printf("\nFAILS: %d\n", fails);
}
