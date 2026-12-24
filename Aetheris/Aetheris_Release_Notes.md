# AETHERIS — Release Notes
**Phreaddee Audio Instruments**  
*Technical DSP & Parameter Reference (Signed-Off Build: 24 December 2026)*

---

## 1. Signal Flow & Zero-Latency Architecture

Aetheris operates as a stereo-in, stereo-out VST3 effect reporting **0 samples of latency** to the host.

1. **Input Stage:** `INPUT` gain trim (`-∞` to `+12 dB`), followed by a dry tap for `MIX` and a soft-clipper (`linear to 0.7`, `tanh` ceiling at `1.0`).
2. **Transient Shaping (`EDGE`):** Fast/slow envelope detector shaping incoming attacks (`-12.6 dB` softening to `+9.5 dB` articulation) with pre-shaping spectral tilt and dynamic `2.5–7 kHz` fatigue control.
3. **Three Parallel Active Feeds (Summed at Unity Alongside Source):**
   * **Movement (`FLOW`):** 4-voice stereo chorus, 6-stage phaser, and upper-range flanger governed by `PHASE` and `TIDE`.
   * **Luminance (`LUMINANCE`):** 12-band spectral energy tracker driving 3 gliding high-Q resonators (`ratios 1.0, 1.52, 2.41`), added beside the source.
   * **Fragments (`FRAGMENTS`):** 2-second rolling capture buffer replaying Poisson-triggered, band-passed micro-slices (`15–120 ms`, `2–6` repeats) with random stereo panning.
4. **Near / Space Split:**
   * **Near Path:** Carries the source, Movement, Luminance, Fragments, `GLOW` 5 kHz air shelf, and `BODY` 250 Hz shelf directly to the `MIX` stage.
   * **Space Path:** Feeds `Gestures` dynamic filters (`HPF` / `LPF`), `BODY` early reflections (`4–16` taps), 4-stage input allpass diffuser, and an 8-line lossless Feedback Delay Network (`29.7–73.3 ms` base times scaled `0.5x–2.0x` by `DISTANCE`, up to `1 ms` per-line modulation).
5. **Space Tone & Shimmer (`GLOW` / `BODY`):** `GLOW` feeds a 2x oversampled (`> 3 kHz`) harmonic exciter and feed-forward octave-up shimmer (`> 3 o'clock`, `60 ms` dual-grain pitch shifter low-passed at `8 kHz`) into the space, while controlling high-frequency decay ratio. `BODY` controls low-band (`< 450 Hz`) decay ratio and diffuser gain.
6. **Hybrid `MIX` & Output:**
   * `Output = (Dry * DryPerspectiveGain) + (MIX * NearProcessed) + (sin(MIX * 90°) * Space)`
   * Dry source remains at unity up to `MIX = 50%`; from `50%` to `100%`, the dry source steps back by `0 dB` (close) down to `-8 dB` (12 o'clock), `-16 dB` (5 o'clock), and `-20 dB` (`100%` DISTANCE) with a `5 kHz` low-pass roll-off right of centre.
   * Followed by `OUTPUT` trim (`-∞` to `+12 dB`) and final soft clip.

---

## 2. Parameter Specification & Travel Curve

* **Knob Travel (`Travel.h`):** Primary bipolar controls (`0.0–1.0`, centre `0.5`) use a non-linear headroom curve mapping `60%` rotation to `0.80` effect, `80%` rotation (7 and 5 o'clock landmarks) to `1.00` effect, and `100%` rotation to `1.25` headroom.
* **UI Layout (`680 × 644`):**
  * **Row 1:** `GLOW`, `FLOW`, `EDGE`
  * **Row 2:** `BODY`, `PHASE` (centre morphing dial), `TIDE`
  * **Row 3:** `LUMINANCE`, `DISTANCE`, `FRAGMENTS`
  * **Utility Bar:** `INPUT`, `IN/OUT` meters (Nebula Violet `#9D7CE8`, burnt orange `> -12 dBFS`, red `> -3 dBFS`), `MIX`, `OUTPUT`.

| Parameter | Range / Default | Functional Role |
| :--- | :--- | :--- |
| **GLOW** | `-100% to +100%` (`0%`) | Air shelf (`5 kHz`), `>3 kHz` exciter, HF decay ratio, octave shimmer (`> 3 o'clock`) |
| **FLOW** | `-100% to +100%` (`0%`) | Depth & mix of 4-voice chorus, 6-stage phaser, and flanger (`> 3 o'clock`) |
| **EDGE** | `-100% to +100%` (`0%`) | Transient attack shaping (`-12.6` to `+9.5 dB`) & dynamic `2.5–7 kHz` control |
| **BODY** | `-100% to +100%` (`0%`) | Low decay ratio (`< 450 Hz`), early reflections (`4–16`), diffusion, `250 Hz` shelf |
| **DISTANCE** | `-100% to +100%` (`0%`) | Room size (`0.5x–2.0x`), RT60 (`0.12 s–25 s`), pre-delay (`0–60 ms`), space level & perspective |
| **TIDE** | `-100% to +100%` (`0%`) | Depth (`0.15–1.15`) and speed (`0.7x–1.5x`) of the 4-stage asymmetric tidal wave |
| **PHASE** | `0.0 to 1.0` endless (`0.25`) | Phase offset (`360° × θ × i`) and rate wander (`0.3 × sin²(180° × θ)`) across voices |
| **LUMINANCE** | `0% to 100%` (`0%`) | Level and activity of the 3-resonator animated spectral layer (`0%` = bit-for-bit off) |
| **FRAGMENTS** | `0% to 100%` (`0%`) | Rate (`0.09–0.94 events/s`) and peak level (`-18` to `-6 dB`) of micro-slice bursts |
| **INPUT / OUTPUT** | `-∞ to +12 dB` (`0 dB`) | Pre-saturation input drive and final output trim |
| **MIX** | `0% to 100%` (`100%`) | Perspective-compensated hybrid dry/wet blend (`0%` = pure dry within `-120 dB`) |

---

## 3. Detailed Control & DSP Specifications

### DISTANCE (Environment Scale & Decay)

| Knob Position | Measured RT60 | Pre-Delay | Space Level | Dry Pull-Back at 100% MIX |
| :--- | :--- | :--- | :--- | :--- |
| **7 o'clock** | `0.12 s` (bright taps `3–25 ms`, `2 kHz` HPF) | `0 ms` | `-22 dB` | `0 dB` |
| **12 o'clock** | `1.82 s` | `12 ms` | `-4 dB` | `-8 dB` |
| **3 o'clock** | `6.08 s` | `30 ms` | `-2.5 dB` | `-12 dB` |
| **5 o'clock** | `14.04 s` | `50 ms` | `-1 dB` | `-16 dB` |
| **100% Turn** | `24.65 s` (`25 s` hard cap) | `60 ms` | `-1 dB` | `-20 dB` |

### GLOW, BODY & EDGE (Spectral & Transient Shaping)
* **GLOW:**
  * **HF Decay Ratio:** `0.25` (7 o'clock) → `0.50` (12 o'clock) → `0.85` (5 o'clock).
  * **Near Air Shelf (`5 kHz`):** `-3 dB` (left) to `+2 dB` (right); `> 3 kHz` 2x oversampled exciter engages right of 12 o'clock.
  * **Octave Shimmer:** Bit-for-bit off at and below 3 o'clock; fades in above 3 o'clock to `-14.5 dB` at 5 o'clock (`knob 0.9`) and `-11 dB` at full turn (`1.0`). Feed-forward into space (zero feedback).
* **BODY:**
  * **Low Decay Ratio (`< 450 Hz`):** `0.3` (7 o'clock) → `1.0` (12 o'clock) → `2.0` (5 o'clock).
  * **Early Reflections & Diffuser Gain:** `4` taps / `0.45` gain (7 o'clock) → `8` taps / `0.60` gain (12 o'clock) → `16` taps / `0.72` gain (5 o'clock).
  * **Space Level & Near Shelf:** Space level trims `±4 dB`; Near path `250 Hz` shelf ranges `-5 dB` to `+3 dB`.
* **EDGE:**
  * **Transient Attack Gain:** `-12.6 dB` (7 o'clock end) to `+9.5 dB` (5 o'clock end); `0 dB` at 12 o'clock.
  * **Spectral Guardrails:** `3.5 kHz` low-pass rounding on the left; `> 3 kHz` air lift paired with dynamic `2.5–7 kHz` attenuation on the right.

### FLOW & PHASE (Modulation Network)
* **Chorus:** `2` voices (`0.3 ms` depth, `-18 dB`) at 7 o'clock; `4` voices (`9, 13, 17, 23 ms` L, `+0.7 ms` R) at `1.2 ms` depth (`-9 dB`) at 12 o'clock; `3.0 ms` depth (`-5.5 dB`) at 5 o'clock. Peak pitch excursion capped `< 25 cents` (`19.0 cents` at 12 o'clock).
* **Phaser:** `6` allpass stages (`200 Hz–4 kHz` sweep), off at 7 o'clock, `-15 dB` (`0.1` feedback) at 12 o'clock, `-4.4 dB` (`0.25` feedback) at 5 o'clock.
* **Flanger:** Off below 3 o'clock; enters from 3 o'clock (`0.3–6 ms` delay, `0.50–0.68` feedback, up to `-6.4 dB` at 5 o'clock).
* **PHASE Dial (`θ = 0.0 to 1.0`, wraps continuously):**
  * `θ = 0.0` (Top / Full Circle): `0°` offset across all sources; unified shared sweep (`~0.4 Hz`).
  * `θ = 0.25` (Left / Left Half, Default): `0°, 90°, 180°, 270°` offsets; independent wandering paths.
  * `θ = 0.50` (Bottom / Outlined Circle): `0°, 180°, 0°, 180°` offsets; peak rate wander (up to `3x` faster).
  * `θ = 0.75` (Right / Right Half): `0°, 270°, 180°, 90°` offsets; half-shared returning alignment.

### TIDE (Asymmetric 4-Stage Tidal Engine)
* **Cycle Structure:** Continuous raised-cosine transitions across **Rise** (`18 s` mean) → **Crest** (`8 s` mean) → **Flow** (`24 s` mean) → **Ebb** (`12 s` mean). Each stage varies by up to `±35%` per cycle while underlying period drifts across `44 s`, `62 s`, and `80 s`. Loud input (`-30` to `-10 dBFS`) shortens Rise by up to `25%`.
* **Modulation Targets (at `±1.0` swing):** Space send `±6 dB`, diffuser gain `±0.1`, movement level `±4 dB`, chorus depth `±50%`, dynamic `Gestures` LPF (`1.5–18 kHz`) and Ebb HPF (up to `340 Hz`), and `Fragments` event rate (`0.5x–1.5x`).
* **Ebb Calibration:** Negative swing is halved at `TIDE` 12 o'clock (`-0.22` vs `+0.45`) and blends smoothly to symmetric full depth at both knob extremes.

### LUMINANCE & FRAGMENTS (0%–100% Texture Layers)
* **LUMINANCE:** 12-band analyser (`150 Hz–10 kHz`) picks weighted targets (`62%` upper-band bias) every `0.4–7 s` (weighted toward short intervals). Three stereo resonators (`1.0, 1.52, 2.41` frequency ratios, `Q 6–20`) glide over `0.05–0.8 s` with `0.3–1.1 octave` wobble. Output follows input envelope, capped at `-6 dB` up to `50%` knob and `-2 dB` at `100%`.
* **FRAGMENTS:** Captures the loudest of 4 candidate windows (`15–120 ms`) from the last `1.0 s` of Movement audio, repeating `2–6` times with `3 ms` fades, `300 Hz–8 kHz` band-pass filtering, random stereo pan, and `250 ms` minimum gap.
  * `25%`: `0.09 events/s` (`-18 dB` peak) | `50%`: `0.26 events/s` (`-12 dB` peak) | `100%`: `0.94 events/s` (`-6 dB` peak).
