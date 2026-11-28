#include "../../Source/Generator.h"
#include <cstdio>
using namespace oort;
int main()
{
    const double fs = 48000; int fails = 0;
    // 1. Attack ramps to 1 in the set time, decay settles on sustain, release falls away
    { Adsr e; e.prepare(fs); e.setTimes(0.1f, 0.2f, 0.5f, 0.3f); e.trigger();
      int reachedOne = -1; float atTen = 0, atSustain = 0; int i = 0;
      for (; i < (int)(fs * 0.1) + 50; ++i) { float v = e.process(true); if (reachedOne < 0 && v >= 1.0f) reachedOne = i; }
      for (; i < (int)(fs * 1.5); ++i) { float v = e.process(true); atSustain = v; }
      float releaseSamples = 0; float v = atSustain; int r = 0; float at99 = 0;
      for (; r < (int)(fs * 2); ++r) { v = e.process(false); if (r == (int)(0.3 * fs)) at99 = v; }
      std::printf("1. attack reaches 1.0 at %.1f ms (want 100), sustain %.3f (want 0.500), %.3f of sustain left after the release time (want ~0.01), finished at %.4f\\n",
                  1000.0 * reachedOne / fs, atSustain, at99 / atSustain, v);
      if (!(std::abs(reachedOne / fs - 0.1) < 0.002 && std::abs(atSustain - 0.5f) < 0.002 && at99 / atSustain < 0.02 && v == 0.0f)) ++fails; }
    // 2. Retrigger: a new note while the level is high restarts the attack from there, never from zero
    { Adsr e; e.prepare(fs); e.setTimes(0.2f, 0.2f, 0.5f, 0.3f); e.trigger(); float peak = 0; for (int i = 0; i < (int)(fs * 1.0); ++i) peak = e.process(true);
      e.trigger(); float first = e.process(true); bool rising = first > peak; float low = 1e9; for (int i = 0; i < 2000; ++i) low = std::min(low, e.process(true));
      std::printf("2. retrigger at sustain %.3f: next sample %.3f, lowest in the next 40 ms %.3f %s\\n", peak, first, low, (low >= peak - 0.01f && rising) ? "OK" : "FAIL"); if (!(low >= peak - 0.01f && rising)) ++fails; }
    // 3. Gate held with no trigger still starts the envelope (switching ADSR on mid-note)
    { Adsr e; e.prepare(fs); e.setTimes(0.01f, 0.1f, 0.6f, 0.2f); float v = 0; for (int i = 0; i < 24000; ++i) v = e.process(true);
      std::printf("3. gate with no trigger: settles at %.3f (want 0.600) %s\\n", v, std::abs(v - 0.6f) < 0.01f ? "OK" : "FAIL"); if (!(std::abs(v - 0.6f) < 0.01f)) ++fails; }
    // 4. Sustain of zero decays to silence while the key is held; no stuck values
    { Adsr e; e.prepare(fs); e.setTimes(0.005f, 0.05f, 0.0f, 0.1f); float v = 1; for (int i = 0; i < 48000; ++i) v = e.process(true);
      std::printf("4. sustain 0: level after 1 s %.5f %s\\n", v, v < 1e-3f ? "OK" : "FAIL"); if (!(v < 1e-3f)) ++fails; }
    // 5. Sub oscillator: one octave below, steady amplitude
    { SubOscillator s; s.prepare(fs); s.setFrequency(65.4f); double c = 0, q = 0, peak = 0; const double w = 2 * 3.14159265358979 * 65.4 / fs;
      for (int i = 0; i < 96000; ++i) { float v = s.process(); if (i >= 48000) { c += v * std::cos(w * i); q += v * std::sin(w * i); peak = std::max(peak, (double) std::abs(v)); } }
      double amp = std::sqrt(c * c + q * q) * 2.0 / 48000;
      std::printf("5. sub oscillator at 65.4 Hz: amplitude %.3f (want 0.800), peak %.3f %s\\n", amp, peak, std::abs(amp - 0.8) < 0.01 ? "OK" : "FAIL"); if (!(std::abs(amp - 0.8) < 0.01)) ++fails; }
    std::printf("\\nFAILS: %d\\n", fails);
}
