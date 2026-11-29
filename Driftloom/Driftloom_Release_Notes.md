# Driftloom — Release Notes & DSP Implementation Reference

**Phreaddee Audio Instruments**  
**Build Date:** 28 November 2026 (Signed-Off Release Architecture)  
**Format:** VST3 Audio Effect (Stereo In / Stereo Out, Apple Silicon `arm64`)  
**Reported Latency:** 32.6 ms (1565 samples at 48 kHz)  
**Accompanying Schematic:** `Driftloom_signal_flow_schematic.pdf` (3 pages: Audio Path, Control Map, Influence Matrix)

> **Note on Knob Scale:** Knob travel changed on 24 November (`Travel.h`). Every reference below to **7 o'clock** or **5 o'clock** describes **80% of physical knob turn** (about 8 and 4 o'clock), which is where the original far end sits. The final fifth of rotation (**80% to 100%**) provides dedicated headroom for extreme gestures and secondary control influences.

---

## 1. Signal Flow & Global Routing

Audio passes through the engine in the order defined by the concepts document (*medium, machine, condition, reflections, added material*):

1. **Input Trim & Soft Clip:** Gain trim (`-inf` to `+12 dB`, default `0 dB`) followed by a soft clipper (linear up to `0.7`, then `tanh`, matching Oort).
2. **Tremor:** Amplitude, stereo balance, and micro-timing fluctuations. Adds a `0.6 ms` base delay.
3. **Wander:** Stereo varispeed delay line (`32.0 ms` base delay). Combined with Tremor, total reported plugin latency is **32.6 ms** (1565 samples at 48 kHz).
4. **Age:** Transient softener, 2x oversampled asymmetric saturation, 5 Hz DC blocker, 120 Hz low shelf, 2nd-order Butterworth low-pass, and mid/side width. Adds zero sample latency (half-band oversampler introduces ~2 samples of uncompensated low-frequency delay on the wet path only).
5. **Echo:** Tape-style delay coupled to Wander's transport offset. Feedback path includes a 1-pole low-pass, mild saturator (`tanh(1.5x) / 1.5`), 15 Hz DC blocker, and soft limiter. Adds zero latency; reports a 10 s tail length to the host.
6. **Dust:** Synthesised crackle, pops, ticks, and hiss added *after* Echo so artefacts are not repeated. Activity-gated with a 3 s hold tail.
7. **Global MIX Blend:** Taps the dry signal after the `INPUT` trim (before soft clip), delays it by the exact 32.6 ms base latency so it aligns with the wet path, and blends using an **equal-power law** (`cos` / `sin` over a quarter turn). At `0%`, Driftloom acts as a latency-compensated bypass (`<-120 dB` residual) while keeping internal modules running for click-free automation.
8. **Output Trim & Soft Clip:** Final gain trim (`-inf` to `+12 dB`, default `0 dB`) followed by the output soft clipper.
* **Pace (Control Engine):** Has no direct audio path. Shapes the slew characteristics of Wander and Tremor modulation streams and adjusts Echo repeat spacing.

---

## 2. Parameters & Knob Travel (`Travel.h`)

All knobs store normalised positions `0.0` to `1.0`, with `0.5` at 12 o'clock (bipolar knobs display `-100%` to `+100%`) across a 288-degree rotary sweep.

| Parameter ID | Function | Default | Range / Notes |
| :--- | :--- | :--- | :--- |
| `WANDER` | Movement of the medium (pitch & speed) | `0.5` (0%) | Bipolar `-100%` to `+100%` |
| `AGE` | Condition of the recording (tone, harmonics, width, transients) | `0.5` (0%) | Bipolar `-100%` to `+100%` |
| `DUST` | Material around the recording (crackle, ticks, hiss) | `0.5` (0%) | Bipolar `-100%` to `+100%` |
| `TREMOR` | Behaviour of the machine (level, balance, micro-timing) | `0.5` (0%) | Bipolar `-100%` to `+100%` |
| `ECHO` | Reflections of the recording (tape delay & print-through bleed) | `0.5` (0%) | Bipolar `-100%` to `+100%` |
| `PACE` | Movement and feel of time (envelope slew & repeat stretch/rush) | `0.5` (0%) | Bipolar `-100%` to `+100%` |
| `INPUT` | Pre-clip input drive | `0.0 dB` | `-inf` to `+12 dB` |
| `OUTPUT` | Post-mix output trim | `0.0 dB` | `-inf` to `+12 dB` |
| `MIX` | Global dry/wet equal-power blend | `100% wet` | `0%` (bypass) to `100%` |
| `SEED` | Internal RNG state (saved in plugin state) | Random per instance | Repeatable on load & offline bounce |

### Non-Linear Knob Travel (`Travel.h`)
Knobs map through a smooth monotone curve (slope between `0.94` and `1.4`):
* **60% turn** delivers what 80% gave in the initial build (`e = 0.80`).
* **80% turn** delivers the full designed 7 o'clock / 5 o'clock specification (`e = 1.00`).
* **100% turn** extends 25% further (`e = 1.25`), reserving the top fifth of travel as headroom for the 12 secondary influence hooks while respecting hard safety caps.

---

## 3. Control DSP Specifications & Measured Performance

### WANDER — *Movement of the medium* (`Wander.h`)
* **DSP Implementation:** A speed deviation signal drives a 4-point Hermite fractional delay read (`32 ms` base delay). Pitch deviation in cents follows `1200 * log2(1 - dDelay/dt)`. Speed is the sum of three bounded, non-repeating mean-reverting random walks (`OrganicMod`): a `0.01 Hz` slow drift, a wow band sweeping from `0.08 Hz` (7 o'clock) through `0.7 Hz` (12 o'clock) to `2.0 Hz` (5 o'clock), and a low-weight `9 Hz` flutter. Integrated with a 15 s leak and `tanh`-limited to `+/- 30 ms`, guaranteeing zero net detune over time.
* **Guardrails:** Must never become a periodic vibrato (strongest spectral peak measured `<= 2.8x` neighbours, well below the 15% periodic power ceiling) or a constant pitch bend (10-minute mean pitch measured `<= 0.114 cents`).

| Position | Dominant Band | Measured Pitch Deviation (1 kHz Sine, 600 s) | Rate of Pitch Change |
| :--- | :--- | :--- | :--- |
| **7 o'clock (80% L)** | `0.03 – 0.3 Hz` | `3.5 cents RMS` (`99.9% < 13.3`, max `15.6`) | `16 cents/sec` |
| **12 o'clock (Centre)** | `0.1 – 2.0 Hz` | `2.2 cents RMS` (`99.9% < 7.5`, max `9.4`) | `27 cents/sec` |
| **5 o'clock (80% R)** | `0.3 – 5.0 Hz` | `4.7 cents RMS` (`99.9% < 15.6`, max `20.7`) | `91 cents/sec` |
| **100% Headroom** | Extended | `3.5 cents RMS` (L, absorbed by 30 ms cap) / `5.3 cents RMS` (R) | — |

---

### TREMOR — *Behaviour of the machine* (`Tremor.h`)
* **DSP Implementation:** Four mean-reverting random signals drive shared level, L/R level balance, shared timing, and L/R timing (`0.6 ms` base delay). On the negative side, an envelope follower (`80 ms` attack, `1.2 s` release) applies `tanh`-curved amplitude sag after loud passages while keeping silence strictly silent.
* **Pitch Guard:** Timing deviation is strictly slope-limited to `0.05%` (`0.87 cents` hard ceiling; `500 us` excursion cap) so Tremor never introduces a secondary pitch wobble.

| Position | Amplitude Movement | Stereo Balance & Timing | Shared Timing |
| :--- | :--- | :--- | :--- |
| **7 o'clock (80% L)** | Slow sag up to `-1.9 dB` (`-1.73 dB` measured, halves in `1.5 s`); `0.168 dB RMS` | L/R time looseness up to `0.5 ms` (`153 us RMS`); L/R level `0.193 dB RMS` | Up to `0.1 ms` (slow) |
| **12 o'clock (Centre)** | `0.052 dB RMS` (`0.17 dB` peak) | `0.043 dB RMS` (`0.13 dB` peak); `6.8 us RMS` (`20 us` peak) | `~20 us` |
| **5 o'clock (80% R)** | `0.582 dB RMS` (`1.77 dB` peak), smooth | `0.620 dB RMS` (`1.9 dB` peak); `62 us RMS` (`0.2 ms` peak) | Up to `0.15 ms` |
| **100% Headroom** | `0.20 dB RMS` (L) / `0.69 dB RMS` (R) | Timing capped under `500 us`; pitch effect `<= 1.02 cents` | — |

---

### AGE — *Condition of the recording* (`Age.h`)
* **DSP Implementation:** Multi-stage character chain:
  1. **Transient Softener:** Compares current level against `10.7 ms` prior and dips fast attacks (with a 25% deadband to protect steady bass notes).
  2. **2x Oversampled Asymmetric Saturator:** `tanh(drive * (x + asymmetry * x^2)) / drive` via a zero-latency two-path allpass half-band filter (flat to 20 kHz at 96 kHz; `>= 63 dB` stopband attenuation above 27.8 kHz; 3rd harmonic aliasing of a 9 kHz tone suppressed to `-77 dB`).
  3. **Tone & Width:** `5 Hz` DC blocker, `120 Hz` low shelf, 2nd-order Butterworth low-pass (geometrically mapped), and Mid/Side width stage.

| Position | Low-Pass (-3 dB) | Saturation (`drive` / `asym`) | Harmonics (-18 dBFS, 1 kHz) | Low Shelf (120 Hz) | M/S Width | Transient Dip (10 ms) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **7 o'clock (80% L)** | `4.5 kHz` | `2.2` / `0.100` | `0.58%` 2nd, `0.57%` 3rd | `0 dB` | `0.20x` | `-3.2 dB` (up to `4.0 dB`) |
| **12 o'clock (Centre)** | `14.0 kHz` | `1.0` / `0.055` | `0.34%` 2nd, `0.13%` 3rd | `0 dB` | `1.00x` | `-1.5 dB` (up to `1.8 dB`) |
| **5 o'clock (80% R)** | `20.0 kHz` | `1.2` / `0.180` | `1.11%` 2nd, `0.19%` 3rd | `+3.0 dB` (`+2.9 dB` @ 30 Hz) | `1.30x` | `-0.3 dB` (up to `0.5 dB`) |
| **100% Headroom** | `3.3 kHz` (L) | — | — | `+3.6 dB` (R) | `0.0` (mono, L) / `1.38x` (R) | — |

---

### DUST — *Material around the recording* (`Dust.h`)
* **DSP Implementation:** 100% synthesised, sample-free procedural noise:
  * **Crackle & Pops:** Seedable Poisson-timed impulses generating damped sines (`2–9 kHz`, `0.15–1.2 ms` decay) with independent stereo placement, plus lower-frequency pops on the negative side.
  * **Hiss:** Independent L/R white noise shaped by a `1.2 kHz` 1st-order HPF and `9 kHz` LPF, modulated by a `1.2 dB RMS` slow level wander.
  * **Activity Gate:** Opens when input exceeds `-60 dBFS`, holds for `3.0 s` after audio stops, and fades over `0.5 s`. As the knob turns past `60%` to `95%` travel on *either* side, the gate progressively overrides open so Dust can act as a standalone sound source in silence.
  * **Signed-Off Hiss Curve (28 Nov):** `hissDb = -75 + 12 * (e / 1.25)^1.3` on the positive side, giving a gentle rise from `-75.0 dBFS` at 12 o'clock to `-63.0 dBFS` at `+100%`.

| Position | Hiss Level (RMS) | Tick Rate & Typical Peak | Pop Rate & Peak |
| :--- | :--- | :--- | :--- |
| **7 o'clock (80% L)** | `-84.0 dBFS` (fades away) | `~8.0 / sec` (`-40 dBFS` peak) | `0.4 / sec` (`-38 dBFS` peak) |
| **12 o'clock (Centre)** | `-75.0 dBFS` | `~0.2 / sec` (`-60 dBFS` peak) | None |
| **5 o'clock (80% R)** | `-66.0 dBFS` | `~1.5 / sec` (`-48 dBFS` peak) | None |
| **100% Headroom** | `-63.0 dBFS` (R) | `9.3 / sec` (L) | — |

---

### PACE — *Movement and feel of time* (`Pace.h`)
* **DSP Implementation:** Applies asymmetric slew to Wander's pitch streams and Tremor's level, balance, and timing streams (geometrically scaled from `1 ms`; untouched at 12 o'clock). Each stream is RMS-compensated (`sqrt(1 + 2 * pi * corner * mean_slew)`) and high-pass mean-corrected (`20 s` running mean) so Pace alters the *envelope feel* of motion without changing its overall amplitude. Also shifts Echo's second and subsequent repeat spacing via a `1 s` glided feedback tap at `(1 + stretch) * T`, leaving the first reflection untouched.

| Position | Modulation Slew (Rise / Fall) | Rising vs. Falling Step Ratio | Echo Repeat Spacing |
| :--- | :--- | :--- | :--- |
| **7 o'clock (80% L)** | `400 ms` rise / `150 ms` fall (laid back) | `0.64x` | Stretches by `+2.0%` per repeat (`714 ms` @ 700 ms base) |
| **12 o'clock (Centre)** | `1 ms` (untouched, no slew) | `1.00x` | `0.0%` (`700 ms` @ 700 ms base) |
| **5 o'clock (80% R)** | `40 ms` rise / `400 ms` fall (eager, forward) | `2.72x` | Shortens by `-2.0%` per repeat (`686 ms` @ 700 ms base) |
| **100% Headroom** | Extended | — | `+/- 2.5%` per repeat |

---

### ECHO — *Reflections of the recording* (`Echo.h`)
* **DSP Implementation:** Stereo `2 s` cubic-interpolated delay line without tempo sync. First tap is unfiltered; feedback loop runs through a 1-pole low-pass, `tanh(1.5x) / 1.5` saturator, `15 Hz` DC blocker, and soft limiter (`loop gain < 1` at all frequencies). Delay time tracks Wander's transport offset (`0.2x` at 7 o'clock, `0.3x` at 12, `0.6x` at 5), so repeats inherit realistic multi-head tape pitch drift without accumulating runaway detune. Knob changes pass through `50 ms` smoothing, a `150 ms` glide, and a `0.5 s/s` slope limit for click-free pitch slides without tape reversal.
* **Negative-Side Thickening & Bleed Ghost:** At 7 o'clock, two extra taps at `1.9x` (`0.6` gain) and `3.1x` (`0.35` gain) create intimate doubling, accompanied by a non-recirculating **print-through bleed ghost** `0.55 s` later (`1.6 kHz` low-pass + 2 allpass stages per channel; `-30 dB` at 7 o'clock, `-39 dB` at 9 o'clock, silent from 12 o'clock upward).

| Position | Delay Time (`45 * (6/45)^|p|` or `(700/45)^p`) | Wet Level | Feedback | Loop Low-Pass | Special Behaviour |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **7 o'clock (80% L)** | `6.0 ms` (`13.4 ms` @ 9 o'clock) | `-10 dB` | `0.15` | `12 kHz` (open) | 3 short taps + `-30 dB` print-through bleed ghost at `0.55 s` |
| **12 o'clock (Centre)** | `45.0 ms` | `-22 dB` | `0.12` | `8 kHz` | Single subtle reflection (`+0.7 dB` on steady tone) |
| **5 o'clock (80% R)** | `700.0 ms` (`233 ms` @ 3 o'clock) | `-6 dB` | `0.82` | `3 kHz` (darkens per repeat) | Evolving, darkening tape repeats |
| **100% Headroom** | `3.6 ms` (L) / `864.0 ms` (R) | `-3 dB` cap | `0.90` cap | — | — |

---

## 4. Secondary Influence Matrix (`Influence.h`)

The six controls form a single closed directional loop (`WANDER -> TREMOR -> ECHO -> PACE -> DUST -> AGE -> WANDER`). Each control borrows subtle character from one neighbour when turned left and a different neighbour when turned right—**12 directional relationships total**, computed once per 32-sample block from raw knob positions (zero recursion, bit-for-bit off when either knob is centred).

### Strength Formula
1. `p = 2 * knob - 1` (`-1` to `+1`), mapped through effect travel `e = travel(|p|)` (`0` at centre, `1.0` at 80% turn, `1.25` at 100% turn).
2. Active only on the primary control's turned side (`0` otherwise).
3. `strength = clamp(sign(p_source) * e(primary)^2 * e(source)^2, -1.5, +1.5)`, smoothed per module with a `50 ms` one-pole filter.

### All 12 Directional Hooks (Signed-Off Values at `strength = 1.0`)

| Primary Control | Side | Source Control | Hook Name | Behaviour & Signed-Off Parameters |
| :--- | :--- | :--- | :--- | :--- |
| **WANDER** | Left (`-`) | **TREMOR** | **Stick-Slip** | Adds pitch jerks that ease back. Source R: `3/sec`, `1.2 cents`, `60 ms` decay. Source L: `0.8/sec`, `3.0 cents`, `250 ms` decay. |
| **WANDER** | Right (`+`) | **AGE** | **Tone Follows Speed** | Blends a `9 kHz` LPF at 50% whose cutoff sweeps `+/- 1 kHz` with pitch (`+0.98` corr when Source R, `-0.98` when Source L). |
| **AGE** | Left (`-`) | **WANDER** | **Channel Drift** | Independent L/R micro-pitch drift (`~0.04 ms`, `0.2 cents RMS`) blurring stereo focus (`0.5 Hz` when Source R, `0.15 Hz` when Source L). |
| **AGE** | Right (`+`) | **DUST** | **Drive Noise** | Modulates saturation drive. Source R (hiss): `8% RMS` smooth wander at `6 Hz`. Source L (crackle): sparse jumps up to `+45%` (`25 ms` decay). |
| **DUST** | Left (`-`) | **AGE** | **Tick Brightness** | Shifts crackle/tick pitch by up to `+/- 0.8 octave` (brighter when Source R, duller when Source L). Hiss unaffected. |
| **DUST** | Right (`+`) | **PACE** | **Hiss Breath** | Smooth random walk on hiss level (`2.5 dB RMS` at 1.0, hard-capped at `+/- 6 dB`). Source R: `0.8 Hz` quick breath. Source L: `0.05 Hz` slow swell. |
| **TREMOR** | Left (`-`) | **WANDER** | **Timing Follows Pitch** | Shared timing tracks `0.5 Hz` low-passed Wander pitch at `12 us/cent` (in-phase when Source R, inverted when Source L; obeys `0.05%` slope cap). |
| **TREMOR** | Right (`+`) | **ECHO** | **Stereo Flutter** | Independent L/R gain flutter on Echo return (`~1 dB RMS`; `0.8 Hz` slow when Source R, `5.0 Hz` fast when Source L). |
| **ECHO** | Left (`-`) | **TREMOR** | **Jitter & Offset** | Adds `0.100 ms` fixed L/R delay offset + `0.015 ms RMS` smooth jitter (`4 Hz` when Source R, `0.6 Hz` when Source L) to prevent static comb filtering. |
| **ECHO** | Right (`+`) | **PACE** | **Repeat Looseness** | Random wander on repeat spacing (2nd repeat onward). Source R: `0.22% RMS` at `0.3 Hz`. Source L: `0.60% RMS` at `0.08 Hz` (up to `17 cents` pitch bend at 700 ms). |
| **PACE** | Left (`-`) | **ECHO** | **Movement Echo** | Mixes a delayed, `12%`-wobbled (`0.25 Hz`) copy of Pace's slewed movement streams at `0.30` share (`0.45` cap). Source L: `0.30 s` close copy. Source R: `1.20 s` distant copy. |
| **PACE** | Right (`+`) | **DUST** | **Movement Grain** | Injects fine restlessness into movement streams (`2.5` unit cap). Source R (hiss): `6 Hz` continuous fidget (`0.35` units). Source L (crackle): `2/sec` sparse nudges (`1.0` unit, `5 ms` rise, `180 ms` fade). |

---