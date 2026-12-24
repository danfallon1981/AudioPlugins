# AETHERIS — Build Notes
**Phreaddee Audio Instruments**  
*Engineering & Verification Log (Signed-Off Build: 24 December 2026)*

---

## 1. Product Philosophy & Design Intent
* **Core Identity:** Stereo VST3 spatial and spectral audio effect for macOS (Apple Silicon `arm64`) in Ableton Live. No MIDI, no tempo sync.
* **Temperament (*Fluid Power*):** Space is at the centre of the instrument—an environment that moves, gathers, recedes, and changes organically rather than behaving like a frozen algorithmic room.
* **Range & Design Test:** Must deliver both a barely perceptible sense of physical place on one end and an enormous, hovering near-drone environment on the other.
* **Suite Boundaries:**
  * **Fragments** stays sparse and Poisson-triggered so **Fluxion** retains ownership of rhythmic delay networks.
  * **Glow** uses a gentle harmonic exciter so **Caldera** retains ownership of saturation.
  * **Flow** caps chorus pitch excursion at `25 cents` so **Driftloom** retains ownership of tape pitch drift.
* **Defaults & Stability Rule:** Primary controls default to 12 o'clock (`0.5`), `LUMINANCE` and `FRAGMENTS` default to `0%` (bit-for-bit off), and `PHASE` defaults to `0.25` (left half). Once signed off, any later features default to zero contribution so saved DAW sessions never shift.
* **Suite Palette:** Obsidian Slate canvas (`#16181D`), panel (`#22252C`), outline (`#3A3E48`), and **Nebula Violet (`#9D7CE8`)** accent.

---

## 2. Development Toolchain & Workflow
* **Toolchain:** Sublime Text, CMake, Xcode, JUCE 8 (`AUDIOPLUGINS/JUCE` alongside `AUDIOPLUGINS/Aetheris`).
* **Build Commands:**
  ```bash
  cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64
  cmake --build Build --config Debug
  ```
* **DSP Architecture Rule:** All core DSP headers rely strictly on the C++ standard library (`std::`) so they compile and pass standalone verification outside JUCE.

---

## 3. Repository & Source File Layout

| File | Responsibility |
| :--- | :--- |
| `CMakeLists.txt` | JUCE 8 VST3 effect target, stereo bus, embedded Montserrat fonts |
| `Source/PluginProcessor.h, .cpp` | Parameter layout, control-rate smoothing, routing, state/seed recall |
| `Source/PluginEditor.h, .cpp` | `680 × 644` window, bipolar arcs, `PHASE` morphing dial, violet/amber/red meters |
| `Source/DspCommon.h` | Cubic delay line, allpass filters, soft clip (`linear to 0.7, tanh to 1.0`) |
| `Source/OrganicMod.h` | Bounded random walks, envelope followers, Poisson event generator, slew |
| `Source/Oversampler.h` | Zero-latency 2x allpass half-band oversampler for `GLOW` exciter |
| `Source/Crossover.h` | Phase-compensated Linkwitz-Riley band split for `BODY` |
| `Source/Travel.h` | Driftloom-style knob travel curve (`0.80` at 60%, `1.00` at 80%, `1.25` at 100%) |
| `Source/Space.h` | Early reflections, 4-stage input allpass diffuser, 8-line lossless FDN |
| `Source/Movement.h` | 4-voice stereo chorus, 6-stage phaser, upper-range flanger |
| `Source/Tide.h` | 4-stage asymmetric tidal engine (`Ebb → Rise → Crest → Flow`) |
| `Source/Phase.h` | Continuous phase offset and rate-wander mapping across modulation sources |
| `Source/PhaseDial.h` | Endless rotary custom UI control with morphing circle/crescent geometry |
| `Source/Tone.h` | `GLOW` exciter/air shelf, `BODY` density/low decay, `EDGE` transient shaper |
| `Source/Shimmer.h` | Feed-forward octave-up dual-grain pitch shifter (`60 ms` grains) |
| `Source/Luminance.h` | 12-band spectrum analyser driving 3 gliding high-Q resonators |
| `Source/Fragments.h` | 2-second rolling capture buffer with Poisson micro-slice playback |
| `Source/Gestures.h` | Dynamic high-pass/low-pass spatial filters linked to `TIDE`, `GLOW`, and `DISTANCE` |
| `Tests/dsp/, Tests/host/` | Standalone DSP unit tests and headless plugin host verification |

---

## 4. Iterative Build Milestones (Stages 1–8)

* **Stage 1 — Shell, Space Engine & MIX Law Test (23 Dec 2026):**
  * Built `Space.h` (4 input allpasses + 8-line FDN) and `DISTANCE` control.
  * Tested Equal-Power vs. `MIX_HYBRID` law at `50%` MIX on white noise: Equal-Power produced `+2.6` to `+3.0 dB` boost; `HYBRID` held within `+0.1` to `+0.7 dB`.
  * Measured RT60 decay against targets: `1.82 / 1.80 s` (12 o'clock), `6.08 / 6.16 s` (3 o'clock), `14.04 / 14.00 s` (5 o'clock), `24.65 / 25.0 s` (100%).
* **Stage 2 — Movement (`FLOW`) & `HYBRID` Sign-Off (23 Dec 2026):**
  * Signed off `HYBRID` as the permanent `MIX` law and removed temporary `Makeup.h`.
  * Added `Movement.h` (4-voice chorus + 6-stage phaser) feeding both the Near path and Space path. Measured peak chorus pitch deviation at `3.1`, `19.0`, and `24.6 cents` across knob positions `0.1`, `0.5`, and `0.9`.
* **Stage 3 — Tidal Engine (`TIDE`) (23 Dec 2026):**
  * Added `Tide.h` with `Rise (18 s) → Crest (8 s) → Flow (24 s) → Ebb (12 s)` raised-cosine ramps, `±35%` per-cycle length variation, and internal `44 / 62 / 80 s` cycle drift.
  * Added `±4 dB` movement level swing alongside `±6 dB` space send and `±0.1` diffusion swing so tidal breathing remains audible at 12 o'clock.
* **Stage 4 — `GLOW`, `BODY`, `EDGE` & Shimmer (23 Dec 2026):**
  * Lifted negative Ebb swing at `TIDE` 12 o'clock (`-0.22` vs `+0.45`) for a warmer default resting state.
  * Built `Tone.h` and `Shimmer.h` (strictly off up to 3 o'clock, feed-forward octave-up into space above 3 o'clock). Verified bit-for-bit identity at 12 o'clock against Stage 3.
* **Stage 5 — Perspective `MIX`, Flanger & Filter Gestures (23 Dec 2026):**
  * Refined `MIX` above `50%`: dry source stays at unity up to `50%`, then steps back from `50%` to `100%` by an amount scaled by `DISTANCE` (`0 dB` close, `-8 dB` at 12 o'clock, `-16 dB` at 5 o'clock, `-20 dB` at max) with a `5 kHz` roll-off on the right.
  * Strengthened `GLOW`, `BODY`, `EDGE`, and `Shimmer` (`-11 dB` max); added upper-range flanger (`FLOW > 3 o'clock`) and `Gestures.h` dynamic filters.
* **Stage 6 — `LUMINANCE` & CPU Optimisation (23 Dec 2026):**
  * Eased upper `TIDE` and `FLOW` extremes based on listening tests.
  * Built `Luminance.h` (12-band spectral listener + 3 gliding resonators, bit-for-bit off at `0%`).
  * Added bypass skipping for idle `GLOW`, `EDGE`, and flanger paths, dropping CPU back into the `4.6–5.6%` range.
* **Stage 7 — `FRAGMENTS` & Intermittent `LUMINANCE` Tuning (23 Dec 2026):**
  * Tuned `Luminance.h` for faster, wider, more intermittent bursts (`0.3–1.1 octaves`, `0.05–0.8 s` glide, `0.4–7 s` intervals weighted short).
  * Built `Fragments.h` selecting the loudest of four candidate windows from the last second, `15–120 ms` slices, `2–6` repeats, `300 Hz–8 kHz` band-pass, random pan, and `3 ms` fades.
* **Stage 8 & Final Window Sign-Off — `PHASE` & Layout Polish (23–24 Dec 2026):**
  * Built `Phase.h` and custom `PhaseDial.h` (endless rotary dial, `0.25` default bit-for-bit identical to Stage 7).
  * Signed off final `680 × 644` panel layout: Row 1 (`GLOW`, `FLOW`, `EDGE`), Row 2 (`BODY`, `PHASE`, `TIDE`), Row 3 (`LUMINANCE`, `DISTANCE`, `FRAGMENTS`), plus bottom utility bar.

---

## 5. Verification Tests & Benchmarks

* **Latency:** `0 samples` reported (`~2 samples` low-frequency group delay through 2x half-band allpass oversampler).
* **CPU Footprint:** `~4.6%` of one core at `48 kHz` (`512`-sample buffer) with all layers active.
* **Memory Footprint:** A few megabytes per instance (lightweight FDN + `2 s` capture buffer).
* **Automated Test Gate (`Tests/dsp/` & `Tests/host/`):**
  * **Off-State Identity:** `Shimmer` (`≤ 3 o'clock`), `Luminance` (`0%`), `Fragments` (`0%`), and `Phase` (`0.25`) verified bit-for-bit identical to bypassed modules; `MIX = 0%` matches input within `-120 dB`.
  * **Stability & Denormals:** `60 s` full-scale noise soak across `44.1 / 48 / 96 kHz`, random block sizes (`1, 7, 512, 4096`), and instant parameter jumps (`3 seeds`): zero `NaN`/non-finite values, peak `≤ 1.0`, zero denormal CPU spikes on silent tails.
  * **Recall & Determinism:** Saved/reloaded plugin states produce identical offline renders; `Tide` verified across `30` simulated minutes with non-repeating cycles within `±35%` of mean stage lengths.

---

## 6. Key Lessons & Engineering Notes
* **Perspective-Aware `MIX`:** Holding the dry source at unity through `50%` MIX and attenuating/darkening it from `50%–100%` proportional to `DISTANCE` lets the control act as a parallel send in its lower half and a physical depth control in its upper half.
* **Feed-Forward Shimmer Safety:** Routing the octave-up pitch shifter from the source into the space input (rather than inside the FDN feedback loop) prevents runaway pitch climbing and guarantees loop gain remains strictly `< 1.0`.
* **Session Headroom Note:** No automatic drone limiter is placed on the space path; when pushing `DISTANCE` past 5 o'clock (`14–25 s` RT60) with high `BODY` on sustained chords, manage bus headroom via `INPUT` or `OUTPUT`.
* **Pending Final Step:** Compile final signed-off source in Xcode on Apple Silicon (`arm64`) and verify live CPU/UI behaviour inside Ableton Live.
