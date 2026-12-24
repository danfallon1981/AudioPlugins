# FLUXION — Build Notes
**Phreaddee Audio Instruments**  
*Engineering Log, Architecture Decisions & Verification Reference*

---

## 1. Product Philosophy & Design Intent
* **Core Concept:** Fluxion is a stereo VST3 audio effect for macOS (Apple Silicon / `arm64`) built as a kinetic delay network of interconnected chains, rhythmic gating, and independent capture engines (**Loop** and **Hold**).
* **Temperament (*Tethered Chaos*):** Designed to travel far from the input source while maintaining a recognizable sonic link and an intuitive way back. Unpredictability is bounded and recoverable.
* **Design Guardrails:** Must never become a generic multi-tap delay, a standard tempo delay with decorative LFO modulation, or an uncontrollable feedback experiment.
* **Visual Identity:** Obsidian Slate canvas (`#16181D`), dark panel surfaces (`#22252C`), subtle outlines (`#3A3E48`), embedded **Montserrat Regular & Bold** typography, and **Electric Cyan (`#00B4D8`)** signature accent.
* **Foundation:** Rebuilt from the **Caldera** C++ shell (`CMakeLists.txt`, `PluginProcessor`, `PluginEditor`, `DspCommon.h`, `OrganicMod.h`, `Oversampler.h`, `Crossover.h`, and test harness) rather than extending the original simple delay prototype.

---

## 2. Development Workflow & Engineering Rules
* **Directory Layout:** `AUDIOPLUGINS/JUCE` (JUCE 8) alongside `AUDIOPLUGINS/Fluxion`, compiled via Xcode on Apple Silicon (`cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64` followed by `cmake --build Build --config Debug`).
* **Standalone DSP Isolation:** All DSP headers in `Source/` rely strictly on the C++ standard library so they can be compiled and verified outside the plugin host via standalone `g++` test binaries.
* **Defaults Protection Rule:** All nine main bipolar controls default to `0.5` (12 o'clock), establishing a clean, musical `1/4`-note (`500 ms` at `120 BPM`) delay at `1000 Hz` (`Q = 0.3`, `45%` feedback, `35%` wet). Any future feature defaults to zero contribution at 12 o'clock, and the centre state is measured in every release.
* **Audio-Thread Safety:** Zero heap allocations on the audio thread; all delay, Loop, and Hold buffers are pre-allocated during `prepareToPlay`. Denormal protection and flush-to-zero guards are active in all feedback paths.

---

## 3. Repository & Source File Layout

| File / Folder | Role & Contents | Origin |
| :--- | :--- | :--- |
| `CMakeLists.txt` | JUCE 8 VST3-only target (`Fx` category, stereo bus, no MIDI, embedded Montserrat fonts) | Adapted from Caldera |
| `Source/PluginProcessor.h, .cpp` | Parameter tree, control-rate smoothing, host transport sync, seed state & offline reseed | Extended from Caldera |
| `Source/PluginEditor.h, .cpp` | `900 × 644` UI layout, 3×3 control grid, Loop/Hold panels, shared I/O utility bar, meters | New layout on Caldera look-and-feel |
| `Source/DspCommon.h` | Cubic-interpolated `DelayLine`, `softClip` (linear to `0.7`, then `tanh`), DC blocker, allpass | Caldera + Driftloom allpass |
| `Source/OrganicMod.h` | `Rng`, `OrnsteinUhlenbeck`, `SmoothWalk`, `BoundedWalk`, `MultiTimescale`, `PoissonEvents`, `AsymmetricSlew`, `EnvelopeFollower` | Copied unchanged from Caldera |
| `Source/Oversampler.h` | Zero-latency allpass half-band `2x` oversampler for `CHARACTER` analogue saturation | Copied unchanged from Caldera |
| `Source/Crossover.h` | Phase-compensated Linkwitz-Riley 4th-order (`LR4`) crossover at `400 Hz` for `DIFFUSE` | Adapted from Caldera |
| `Source/HostClock.h` | 17-step Sync grid maths, next-boundary quantization, free-running MS fallback clock | New |
| `Source/Chains.h` | `ORBIT` octave bandpass bank, `COMPLEXITY` chain weighting & timing inversion, 5 stereo delay chains | New |
| `Source/CharacterStage.h` | Shared `CHARACTER` (ping-pong & 2x asymmetric saturation), `DIFFUSE`, and `WANDER` processing (`LayerStage.h` shared with Loop/Hold) | New |
| `Source/Gate.h` | Grid-locked square (`2 ms` edge smoothing) and sine-like wet-bus rhythmic gate | New |
| `Source/Loop.h` | 5-state boundary-quantized phrase looper (`Idle`, `StartScheduled`, `Recording`, `StopScheduled`, `Playback`) | New |
| `Source/Hold.h` | Retroactive ring-buffer capture, non-destructive `HOLD_LEN` windowing (`10%` crossfade), `50 ms` release | New |
| `Resources/` | `Montserrat-Regular.ttf` and `Montserrat-Bold.ttf` (OFL) | Unchanged |
| `Tests/dsp/`, `Tests/host/` | 9 standalone DSP test suites + real plugin host test runner (`Checks A–UU`) & editor snapshot mode | Adapted from Caldera |

---

## 4. Iterative Build Milestones (10–13 December 2026)
* **Stage 1 (10–11 Dec) — Shell & Timing Foundation:** Built `HostClock.h`, 17-position `GRID` (including dotted divisions), `SYNC/MS` switch, stereo delay with feedback protection (`8 kHz` LP, `tanh`, `15 Hz` DC blocker, soft clip), and shared I/O strip. Upgraded delay read positions from `float` to `double` after catching a subtle target-glide rounding offset.
* **Stage 2 (11 Dec) — Frequency Architecture:** Implemented `ORBIT` (`250 Hz–4 kHz`), `COMPLEXITY` octave chain levels (`-4 dB` secondary, `-8 dB` tertiary), `Q` scaling (`0.3` to `4.0` with `+4.5 dB` endpoint makeup), and left/right octave timing inversion with a `16 s` per-chain cap.
* **Stage 3 (11–12 Dec) — Feedback Character & 3×3 Grid:** Built `PRESENCE`, `CHARACTER` (left ping-pong, right `2x` oversampled asymmetric saturation), `WANDER` (left slow filter/balance drift, right `≤ 3 cents/pass` bounded delay walk), `GATE` (wet-bus square/sine cycle), and `DIFFUSE` (`400 Hz` LR4 split + dual allpass diffusers with early feedback read compensation). Established the `680 × 644` 3×3 control grid.
* **Stage 4 (12 Dec) — Loop Engine:** Built sample-accurate next-boundary Loop capture (`60 s` pre-allocated stereo buffer, `4-bar` / `8 s` limit), `PRE/POST` source select, `CLEAR` (`20 ms` fade), regenerative `LOOP_FB` through `CHARACTER`/`DIFFUSE`, and expanded window width to `900 × 644` to house the right-hand capture panels.
* **Stage 5 (13 Dec) — Hold Engine & Mix Bypass:** Built retroactive `HOLD` (`32 s` running ring buffer), `PRE/POST/LOOP` source switching, non-destructive `HOLD_LEN` (`100%` down to `1 ms` with `10%` crossfade seam), and `LOOP_MIXBYP` / `HOLD_MIXBYP` switches (`20 ms` crossfade) so captured layers can play independently at `MIX = 0%`.
* **Stage 6 (13 Dec) — Integration & Listening Refinements:** Boosted `DIFFUSE` strength after listening tests (allpass gain `0.6 → 0.7`, low tilt `1.5 → 2.0 dB`, right LP floor `3.0 → 2.5 kHz`, `0.8` power curve), added `HOLD_VOL` (`-∞` to `+6 dB`), and locked all open design decisions.

---

## 5. Verification, Benchmarks & Soak Testing
All automated tests were verified with **`FAILS: 0`** before macOS Xcode compilation and Live auditioning:

* **Standalone DSP Suites (9 Files):** Verified `HostClock` (boundary math at `60`, `120`, `174.5 BPM` across `4/4`, `3/4`, `7/8` plus transport fallback), `Chains` (octave centres, `Q` curves, timing inversion, `16 s` cap), `Feedback` (`60 s` full-scale noise stability + `40 s` decay `< 1e-5`), `Character`, `Diffuse` (all-band gain `≤ 0 dB` across 54 settings, repeat timing within `0.4 ms`), `Wander` (1-hour simulation: peak `2.996 cents`, RMS `1.75 cents`, mean `0.00 cents`, dry bit-identical), `Gate` (`> 170 dB` left isolation, `46 dB` right depth), `Loop` (sample-exact boundary capture, `100-pass` bit-identical playback at `0%` feedback), and `Hold` (non-destructive length sweep, locked Grid division).
* **Host Integration Suite (`Checks A–UU`):** Verified bus layout, `0` reported latency, exact echo timing across all 17 Grid steps, sample rates from `44.1 kHz` to `192 kHz`, block-size invariance (`1`, `7`, `512`, `4096` samples bit-identical), offline render repeatability via `SEED`, state recall, end-to-end parameter automation (`max step 0.31`), random transport jumps, and denormal immunity (silence CPU = `0.95×` active audio CPU).
* **Centre-State Calibration:** A `1 kHz` sine at `-18 dBFS` rises by `+2.9 dB` at default `35%` wet (summing with its `500 ms` / `24,000-sample` echo at `120 BPM`); silent input yields exact digital silence (`0.0`).
* **Multi-Seed Soak Test:** Three random seeds run for `150–180 s` each at `44.1`, `48`, and `96 kHz` under randomized block sizes, rapid knob jumps, full-scale noise/clicks/DC/square waves, and erratic host jumps. Zero `NaN`/non-finite samples, peak `≤ 1.0`, `5 s` RMS average `≤ 0.16`, and `100 s` post-silence decay `< 1e-5`.
* **CPU & Memory Footprint:**
  * **CPU:** `~4.9%` of one core at `48 kHz` with all five chains, Loop, Hold, and every modulation stage active (`3%–8%` across `44.1–96 kHz` during soak).
  * **RAM:** `~77 MB` per instance at `48 kHz` (`155 MB` at `96 kHz`, `309 MB` at `192 kHz`) due to power-of-two buffer rounding (`21.8 s` per chain at `48 kHz`), `60 s` stereo Loop buffer, and `32 s` stereo Hold ring.

---

## 6. Key Engineering Lessons & Future Roadmap
* **Key Lessons Carried Forward:**
  * Storing delay read positions as `double` rather than `float` prevents subtle drift/offset bugs during long delay glides.
  * Compensating feedback read taps by the `~10 ms` group delay of the `DIFFUSE` allpass network keeps diffused repeats locked to the Grid without sacrificing wash.
  * Adding `MIX BYPASS` switches to capture layers turns a complex delay effect into a dual-purpose live performance looper without altering the core signal flow.
* **Future Polish & Suite Roadmap:**
  * **Memory Optimization:** Replace power-of-two delay buffer rounding (or cap high-sample-rate chain buffers) to reduce the `309 MB` footprint at `192 kHz`.
  * **Wander on Loop Rewrite:** Optionally allow `WANDER` to act inside the `LOOP_FB` rewrite path for tape-loop pitch aging.
  * **Release Packaging & Next Instrument:** Add factory preset bank, resizable window support, and AU target; carry lessons forward into **Aetheris** (Phaser / Chorus / Reverb), the final unit in the Phreaddee suite.
