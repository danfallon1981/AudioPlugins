# Caldera Build Notes
**Phreaddee Audio Instruments**  
*Engineering Process, Testing, Architecture & Roadmap (as of 6 December 2026)*

---

## 1. Project Overview & Philosophy

- **Target Platform:** VST3 audio effect for Ableton Live on Apple Silicon macOS (`arm64`), stereo in / stereo out, no MIDI.
- **Sonic Identity:** A nonlinear sound-shaping instrument built around **controlled power** and **conditional unpredictability**. At ordinary settings (Simmer), it acts as a hot, tasteful, deterministic tape-style saturator; pushed deliberately, it roars.
- **Suite Role:** Third in the Phreaddee Audio Instruments build order (`#E85D24` Molten Ember accent). Caldera owns dedicated saturation and nonlinear dynamics in the suite family, whereas Driftloom's Age uses saturation strictly for subtle tape character.
- **Original Design:** Built from first principles rather than modelling any specific hardware unit.

---

## 2. Development Workflow & Rules

- **Directory Layout:** Delivered as `Caldera.zip`, extracted alongside JUCE 8 as `AUDIOPLUGINS/JUCE` and `AUDIOPLUGINS/Caldera`.
- **Toolchain:** Sublime Text, CMake, Xcode, JUCE 8.
- **Clean Build Protocol:** Whenever `CMakeLists.txt` changes, delete the `Build` folder and run from inside `Caldera`:
  ```bash
  cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64
  cmake --build Build --config Debug
  ```
- **DAW Testing Protocol:** Rescan plugins in Ableton Live and remove/re-add the device whenever parameters change.
- **Defaults Rule:** All four triangle knobs default to `0.5` (12 o'clock, the **Simmer** sound). Once agreed, the Simmer sound is locked and verified bit-for-bit in every release; any subsequent addition contributes `0` at centre.

---

## 3. Repository & File Layout

All core DSP headers use only the C++ standard library so they can be compiled and verified in standalone test binaries outside JUCE.

| File | Role & Status |
| :--- | :--- |
| `CMakeLists.txt` | JUCE 8 plugin target (VST3 only, stereo effect bus, embedded Montserrat fonts) |
| `Source/PluginProcessor.h, .cpp` | Parameter layout, control-rate smoothing, routing, state/seed serialisation, Redux-linked output ceiling |
| `Source/PluginEditor.h, .cpp` | `680 × 600` window, custom LookAndFeel, triangle geometry, segmented meters |
| `Source/DspCommon.h` | Delay line, soft clip (`linear to 0.7, then tanh`), 5 Hz DC blocker (copied unchanged from Driftloom) |
| `Source/OrganicMod.h` | Seeded RNG and bounded random walks for Fracture, Erosion, and hooks 1 & 3 (copied from Driftloom) |
| `Source/Travel.h` | Nonlinear knob travel curve with 30% headroom (`e = 1.00` at 80%, `1.30` at 100%) |
| `Source/Oversampler.h` | Zero-latency allpass half-band oversampler extended to 4x |
| `Source/Crossover.h` | Phase-compensated 4th-order Linkwitz-Riley three-band split (`150 Hz` and `600 Hz`, plus `300 Hz` and `3 kHz` for Fracture) |
| `Source/Mass.h` | Three-band Erosion & Compaction processing + Mass influence hooks (1, 2, 11, 12) |
| `Source/Pressure.h` | Linked-detector compressor, asymmetric clipper, wavefolder + Pressure influence hooks (3, 4, 7, 8) |
| `Source/Heat.h` | Simmer shaper, Combustion Chebyshev bank, Fracture three-band shaper + Heat influence hooks (5, 6, 9, 10) |
| `Source/Redux.h` | Parallel continuous bit-reduction branch, Vent gate/tap crossfade, and 250 ms correlation-aware RMS level match |
| `Source/Influence.h` | Calculation of all 12 directional hook strengths, Vent scaling, Vent side weights, and target gate |
| `Source/Makeup.h` | 3D trilinear automatic makeup gain table (`4,851` points across Mass, Heat, and Pressure) |
| `Resources/` | Montserrat Regular and Bold (`OFL` licence) |
| `Tests/dsp/` | 8 standalone DSP test suites (`82` + `48` = `130` checks) plus `definition_test` and `makeup_table` tools |
| `Tests/host/` | Real processor & editor test host (`27` checks, `A` through `AA`) plus headless snapshot renderer |

---

## 4. Build Milestones & Status (6 December 2026)

- **30 November 2026 — Shell, Window & Simmer Core:** Parameter layout, state/seed handling, `680 × 600` triangle UI (approved by Dan), 4x allpass oversampler, and Simmer core (`2.00%` 2nd harmonic, `1.20%` 3rd harmonic at `-18 dBFS`, `+2.1 dB` centre makeup) built and verified.
- **4 December 2026 — Primaries Strengthened, Vent & Redux Built:** Built `definition_test` after Dan noted Heat and Mass felt subtler than Pressure; strengthened Fracture, Combustion, Erosion, and Compaction to match Pressure's perceptual definition. Built Vent, continuous Redux (`8 / 4 / 2-bit` stages), correlation-aware RMS matching, Redux-linked `-3 dBFS` output ceiling, and the 3D makeup table.
- **5 December 2026 — Influence System & Mass Hooks:** Built `Influence.h` (including the 40% target gate) and hooks `1, 2, 11, 12` in `Mass.h`. Raised `reduxVentFloor` from `0.6` to `0.7` (`6.06 bits`, `-6 dB` branch at 80% Vent alone) per Dan's listening feedback.
- **6 December 2026 — Heat & Pressure Hooks Complete:** Built hooks `5, 6, 9, 10` in `Heat.h` and hooks `3, 4, 7, 8` in `Pressure.h`. Regenerated the 4,851-point `Makeup.h` table with all 12 hooks active at Vent centred. All `130` DSP checks and `27` host checks pass (`FAILS: 0`), and the build has been auditioned and approved in Live.

---

## 5. UI & Window Specifications

- **Dimensions:** `680 × 600` fixed window (`setSize` called last in editor constructor).
- **Palette:** Shared suite base (`#16181D` canvas, `#22252C` utility panel, `#3A3E48` outlines) with **Molten Ember (`#E85D24`)** accent and embedded Montserrat typography.
- **Triangle Geometry:** `HEAT` (top), `MASS` (bottom left), `PRESSURE` (bottom right), `VENT` (dead centre). Faint static ember hairlines (`~22%` opacity) trace the perimeter and connect each outer node to Vent.
- **Knob & Meter Conventions:** `288°` sweep with outward bipolar fill from a 12 o'clock tick; value readouts remain unfilled until clicked. State names remain hidden on the face so neither side appears "safer."
- **Meter Ramp:** Driftloom orange at bottom → Molten Ember (`#E85D24`) above `-12 dBFS` → dark red above `-3 dBFS`.

---

## 6. Verification Suite & Benchmarks

Every release runs all automated checks to `FAILS: 0`:

- **Standalone DSP Suites (`Tests/dsp`):** `travel` (4 checks), `organicmod` (9), `simmer` (13), `pressure` (15), `heat` (13), `mass` (16), `redux` (12), and `influence_test` (48 checks).
- **Host Integration Suite (`Tests/host`):** 27 checks (`A` to `AA`) testing zero latency (`0` samples), exact `MIX = 0%` dry bypass (`-240 dB`), click-free end-to-end parameter sweeps, offline bounce seed repeatability, and all 12 influence hooks inside the live processor.
- **Aliasing Suppression (4x Oversampling):** At `9 kHz` (`-6 dBFS`), folded 3rd harmonic is `-57.7 dB` (`-17.8 dB` un-oversampled) and folded 5th is `-102.3 dB` (`-33.6 dB` without). At `11 kHz` (`-12 dBFS`), worst folded line is `-88.4 dB` (Implosion), `-67.7 dB` (Rupture), `-61.4 dB` (Fracture), and `-59.9 dB` (Combustion).
- **CPU Cost (`48 kHz`, Stereo, `512`-sample buffer):**
  - Default Simmer state: **`~0.98%` to `1.3%`** of one Apple Silicon core.
  - Extreme corner (all four knobs at `100%`, Fracture + Redux active): **`~9%` to `10%`** of one core.

---

## 7. Engineering Lessons Learned

1. **Multiband Phase Summation:** Scaling and summing the Linkwitz-Riley bands directly avoids adding crossover phase rotation into the dry signal (which initially turned Erosion's dip into a `+3.6 dB` boost).
2. **Warm Filter Fades:** Keeping crossover filters running continuously and fading processing in over `30 ms` prevents clicks when knobs leave 12 o'clock.
3. **Pre-Saturator Harmonics:** Injecting rectified octave content *before* Compaction's saturator (Hook 2) prevents a flat-topped square wave from nullifying even-harmonic generation.
4. **In-Stage Level Matching:** Nonlinear drive/detector hooks (Hooks 7, 8, 9, 10) shift average loudness by up to `4 dB`; running a parallel reference detector/shaper inside the module holds loudness steady so the 3D makeup table remains accurate.
5. **Correlation-Aware Parallel Summing:** Normalising the Redux + main sum by `sqrt(1 + g^2 + 2·g·ρ)` using measured branch correlation `ρ` eliminates phase-addition volume jumps across Vent sweeps.
6. **Target Gate at 12 O'Clock:** Fading each hook in over the first `40%` of its target knob's travel (`min(1, e(target) / 0.5)`) eliminates audible steps as a target leaves centre.

---

## 8. Resolved Decisions & Remaining Roadmap

### Resolved Design Questions
- **Serial Carrier vs. Parallel Busses:** Serial carrier (`Mass → Pressure → Heat`) with the 12-hook influence matrix delivers cohesive interaction without phase cancellation.
- **State Names on UI:** Kept hidden to preserve pure ear-led exploration.
- **Compaction Base-Rate Saturator & Fracture CPU:** Base-rate low-band saturation (`-58.6 dB` max harmonic above `2 kHz`) and `~9%` extreme CPU load confirmed acceptable.

### Remaining Suite & Release Tasks
1. **Factory Presets:** Curate built-in presets covering the 16 Musician's User Guide starting points and verify DAW session recall.
2. **Driftloom Meter Retrofit:** Port Caldera's three-stage meter ramp (orange → Molten Ember → dark red) back into Driftloom while keeping Driftloom's centre-sound tests passing.
3. **Schematic Data Sheets:** Produce a three-page technical PDF schematic (signal flow, control map, influence matrix) matching Driftloom's documentation.
4. **Future Expansion:** Resizable editor window, Audio Unit (`AU`) target alongside VST3, and extracting shared DSP headers (`Oversampler.h`, `Crossover.h`, `OrganicMod.h`) for **Aetheris** and **Fluxion**.
