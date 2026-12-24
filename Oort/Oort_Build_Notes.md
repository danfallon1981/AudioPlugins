# Oort — Engineering Build Notes
*Phreaddee Audio Instruments | Reference Date: 24 December 2026*

---

## 1. Build Status & Target Environment
* **Current Milestone:** All nine synthesis/processing engines (`A1B1` through `A3B3`), renamed panel controls, and the `980 x 710 px` UI are complete and passing all automated standalone DSP and console host tests (`FAILS: 0` across 55 host checks and 6 DSP test suites on Linux).
* **Pending Verification:** Apple Silicon (`arm64`) Xcode build and live audio/MIDI listening session inside Ableton Live on macOS.
* **Framework & Dependencies:** JUCE 8 (`8.0.4`), C++17, VST3 instrument target (`Oort.vst3`). All core DSP headers (`DspCommon.h`, `DungeonProcessor.h`, `ReflektaProcessor.h`, `Generator.h`) depend strictly on the C++ standard library (`std`) for zero-overhead standalone compilation and unit testing.

---

## 2. Build & Compilation Workflow (macOS Apple Silicon)
Directory structure expects `AUDIOPLUGINS/JUCE` alongside `AUDIOPLUGINS/Oort`.

1. **Clean Build Directory:** Whenever `CMakeLists.txt` changes, delete `Oort/Build` before regenerating.
2. **Generate Xcode Project** *(type directly; do not paste multi-line commands to avoid stray spaces)*:
   ```bash
   cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64
   ```
3. **Compile Debug Binary:**
   ```bash
   cmake --build Build --config Debug
   ```
4. **Ableton Live Validation:** Rescan plugins in Live, remove any older instance of Oort from the track, and re-add it whenever parameter counts or IDs change.

---

## 3. DSP Architecture & Implementation Decisions

### 3.1 Signal Routing & Clickless Switching
* **Main Bus Input:** Because Oort is configured as a VST3 instrument with MIDI input, Ableton Live routes external audio ("Audio From" / sidechain routing) into the main input bus (`Bus 0`) rather than an auxiliary sidechain bus.
* **Parallel Generator & Processor Execution:** All generator sources (`Algo`, `Sine`, `Square`, `Saw`, `Noise`) and both delay processors (`Dungeon` and `Reflekta`) run continuously in parallel. Switching `GEN WAVE` or `A/B` algorithms executes a **30 ms crossfade**, eliminating clicks or buffer discontinuities.
* **Envelope (ADSR) Behaviour:** Runs continuously in the background with a `0.5 ms` attack floor and defaults to `Off` so Oort behaves as an immediate drone engine out of the box. Toggling `ADSR` on mid-note picks up the active envelope smoothly; triggering a new MIDI note restarts the attack phase from the current amplitude level.

### 3.2 Generators (`Source/Generator.h`)
* **1,1 `AnalogPair`:** Carrier and modulator with PolyBLEP anti-aliased pulse/saw/sine morphing (`TIMBRE`), squared-law modulator offset up to `24` semitones (`SPREAD`), exponential cross-mod up to `3` octaves (`MODULATE` CCW), and ring-mod level (`MODULATE` CW).
* **1,2 `WaveshapePair`:** Sine modulator phase-modulating a 16-harmonic Chebyshev second-kind sine-series carrier (`TIMBRE` scans 4 shapes; `MUTATE` steps 24 repeatable sets). `MODULATE` sets index up to `8 rad` with modulator feedback CCW and carrier feedback CW. Each shape is peak-normalised. Modulator output feeds `Reflekta`'s audio-rate delay modulation when `TEXTURE` is turned CCW.
* **1,3 `ClusterBank`:** Six sine oscillators initialised with golden-ratio phase spacing to prevent phase cancellation when closed to unison. `TIMBRE` scans four intervals (near-unison, open fifth/octave stack `0/7/12/14/19/24`, minor stack `0/3/7/10/14/17`, quarter-tone cluster). `MODULATE` handles phase feedback (CCW) and inter-oscillator exponential cross-mod (CW); `MUTATE` blends inter-oscillator ring modulation; `TEXTURE` CW injects per-oscillator filtered pitch noise.
* **2,1–2,3 `WavetableBank`:** Four oscillators reading a 25-row x 8-shape wavetable (32 harmonics per shape via Chebyshev second-kind sine series, peak-normalised every 32 samples, with harmonic roll-off above `0.45 * sampleRate`).
  * *Noon Detuning:* Voices sit at `0, +5, -7, +11` cents at noon to create organic slow beating rather than static comb filtering.
  * *Engine-Specific `MODULATE` & `TEXTURE`:* `2,1` applies continuous bit-depth reduction (`16-bit` down to `2-bit`) CCW on `MODULATE` and adds a parallel root sine + filter band-pass morph CCW on `TEXTURE`. `2,2` applies inter-oscillator phase modulation (`3.5 rad`) CCW on `MODULATE` and stereo chorus both ways on `TEXTURE`. `2,3` routes oscillator sum to `Reflekta` audio-rate delay modulation CCW on `TEXTURE` and per-oscillator wavefolding (`gain 1 + 6 * amount`) CW.
* **3,1–3,3 `ClusterScan`:** Four oscillators scanning 8 chord/interval cluster positions (`0/4/7/12`, `0/3/7/10`, `0/5/7/12`, `0/7/14/19`, `0/2/7/9`, `0/1/6/11`, `0/12/19/24`, `0/0.5/12/12.5`) with smoothstep harmonic crossfading. Output level calibrated to `0.3` per oscillator (`0.37` RMS, `0.82` peak at defaults).
  * *Diatonic Quantising (`3,1`):* Total pitch offset (`SPREAD` fan + `SEED`) snaps to a major scale relative to the played MIDI note prior to applying the small noon detune, with a `15 ms` pitch glide to prevent stepping clicks.

### 3.3 Space Processors & Frequency Shifter (`DspCommon.h`, `DungeonProcessor.h`, `ReflektaProcessor.h`)
* **Hilbert Frequency Shifter:** 8-pole allpass Hilbert pair (Niemitalo coefficients), Chain A delayed by 1 sample, achieving `>= 44 dB` image rejection across `+/-1000 Hz` (cubic curve on `SKEW`).
* **Dungeon (`Metallic Delay`):** 8 delay lines (even = L, odd = R), `TIME` scaling `5 ms * 2^(8 * TIME)` (`80 ms` at noon, `1.3 s` max), `DIFFUSE` spreading line ratios (`1.00–2.03`), rotating lines in 3 stages, and adding slow modulation up to `1.5 ms`. `8 kHz` feedback damping keeps the first echo bright.
* **Reflekta (`Diffuse Delay`):** Same 8-line skeleton with 2 in-loop allpass diffusers per line (`gain 0.72 * DIFFUSE`), `5 kHz` damping, `TIME` scaling `4 ms` to `1 s` (`64 ms` / `3072 samples` at 48 kHz noon), line ratios `1.00–1.97`, and audio-rate delay modulation up to `2 ms`.

### 3.4 CV Bus & Non-Synced Drift
* **32-Sample Control Rate:** Destinations (`TIMBRE`, `TUNE`, `SHADE`, `TIME`, `DIFFUSE`) update every 32 samples as `clamp(knob + attenuverter * (CV + drift), 0, 1)`.
* **VCA Control Signal:** `Open` supplies a constant `+0.1` offset so the five unlabelled blue knobs double as fine-tuners; `MIDI` supplies a gate envelope (`3 ms` attack, `250 ms` release); `Audio` supplies an input envelope follower (`4x` gain, clamped to `1.0`, `5 ms` attack / `150 ms` release).
* **Drift Engine:** Five independent LFO pairs at irrational rate ratios (`1.00, 1.31, 0.77, 1.73, 0.57`) summed with a secondary harmonic at `2.31x` rate (`25%` amplitude), quadratic depth scaling (`0.35 * depth^2`), and per-destination depth scaling (`TUNE` scaled to `0.06` for musical pitch drift).

---

## 4. UI Implementation Notes (`Source/PluginEditor.cpp`)
* **Dimensions & Typography:** Fixed `980 x 710 px` canvas with embedded `Montserrat Regular` and `Montserrat Bold` (`FontOptions::withKerningFactor(-0.075f)` on the `40 pt` title).
* **Custom Rendering:** Dotted CV lines are drawn manually rather than via JUCE's dashed-stroke path helper to avoid stray connecting chords across sub-paths. The `2 px` Phosphor Trace (`#39FF88`) border and 22-step quadratic inner glow are rendered in `paintOverChildren` so they frame child controls cleanly.
* **Parameter Attachments:** Value-to-text formatting functions are attached directly to the `AudioProcessorValueTreeState` parameters so `SliderAttachment` instances inherit them automatically.

---

## 5. Automated Test Verification Summary
All tests executed against the final 24 December 2026 build (`FAILS: 0`):
* **Standalone DSP Suites (`Tests/dsp`):** `gen_test`, `a1b2_test`, `cluster_test`, `env_test`, `wavetable_test` (15 checks, `2.7%` single-core CPU at 48 kHz), and `cluster_scan_test` (15 checks, `2.4%` single-core CPU at 48 kHz).
* **Real-Plugin Console Host (`Tests/host`):** 55 passing checks (`A` through `Z1`, including `Y4–Y8` for `A2` engines, `Y9–Y13` for `A3` engines, clickless crossfade checks, and visual editor PNG snapshot verification).

---

## 6. Known Edge Cases & Future Roadmap
* **Comb-Filter Cancellations at Exact 50% MIX:** At default `TIME` (`80 ms`) and `50%` `MIX`, sustained tones at frequencies whose period is an odd half-multiple of `80 ms` (notably MIDI `62` / D3 and `71` / B3 in Ableton) cancel down to `3%–5%` level. Moving `MIX` off centre, raising `DIFFUSE`, or engaging `DRIFT` resolves the cancellation.
* **High-Pitch Cross-Mod Aliasing:** Oscillators are un-oversampled; harmonic roll-off above `0.45 * Fs` prevents table aliasing, though extreme `MODULATE` depths at high pitches will alias.
* **Potential Future Enhancements:**
  * Apple Silicon Xcode build and live sound-check across all 9 algorithms in Ableton Live.
  * Algorithm-dependent VCA placement (currently fixed pre-processor across Bank 1).
  * `SEED`-driven multi-notch filter frequency randomisation.
  * Optional oversampling, AU target, bars-synced non-repeating drift, and window resizability.
