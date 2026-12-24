# FLUXION — Release Notes
**Phreaddee Audio Instruments**  
*As-Built DSP Architecture, Parameter Specifications & Signal Flow Reference (v1.0 — December 2026)*

---

## 1. Overview & System Specifications
* **Plugin Format:** VST3 Audio Effect (`Fx` category, Stereo In / Stereo Out, No MIDI)
* **Platform:** macOS (Apple Silicon / `arm64`), supporting `44.1 kHz` to `192 kHz`
* **Reported Latency:** `0 samples` (`0.0 ms`, zero lookahead)
* **Signature Accent:** Electric Cyan (`#00B4D8`) on Obsidian Slate (`#16181D`)
* **Window Dimensions:** `900 × 644 px` (3×3 Main Control Grid + Right-Side Loop & Hold Panels + Bottom Shared I/O Strip)

---

## 2. As-Built Signal Flow
1. **Input Stage:** `INPUT` trim (`-∞` to `+12 dB`) followed by family-standard soft clipper (linear up to `0.7`, `tanh` curve above). Post-clip signal feeds the **Pre Tap** and **Dry Tap**.
2. **Main Delay Engine (`ORBIT` & `COMPLEXITY`):** Five stereo delay chains fed by parallel 2nd-order bandpass filters spaced in octaves around `ORBIT`. Each chain maintains an independent stereo delay buffer (up to `16 s` nominal / `21.8 s` power-of-two allocated at `48 kHz`) and feedback loop:
   * One-pole low-pass filter (`8 kHz` nominal, lowered by `CHARACTER` right, modulated by `WANDER` left)
   * `tanh` saturation stage
   * `CHARACTER` right `2x` oversampled asymmetric waveshaper (bypassed at 12 o'clock)
   * `15 Hz` DC blocker
   * `DIFFUSE` stage (`400 Hz` LR4 crossover + dual allpass diffusers; feedback read tap is offset earlier by `DIFFUSE` group delay to preserve Grid alignment)
   * Safety soft clipper and `ENERGY` feedback gain (`0.10` to `0.95`, hard-capped at `0.96`)
   * Cross-channel feedback routing (`CHARACTER` left ping-pong) and delay time modulation (`WANDER` right)
3. **Chain Summing (`PRESENCE` & `COMPLEXITY`):** Weighted sum of the five chain outputs forms the **Post Tap** and main wet delay signal.
4. **Capture Layers (`LOOP` & `HOLD`):**
   * **Loop:** Captures `PRE` or `POST` on exact Grid boundaries (up to `4 bars` / `8 s` in MS); playback runs through shared `LayerStage` (`CHARACTER` analogue + `DIFFUSE`) with independent `LOOP_VOL` and regenerative `LOOP_FB`.
   * **Hold:** Continuously records `PRE`, `POST`, or `LOOP` (pre-volume) into a `32 s` retroactive ring buffer; freezes the last Grid division on press and plays back a non-destructive `HOLD_LEN` window through `LayerStage` with `HOLD_VOL`.
5. **Bus Routing (`IN MIX` vs. `BYPASS`):** Loop and Hold independently route either into the main Wet Bus or directly to the post-Mix Bypass Bus (`20 ms` click-free crossfade).
6. **Wet Gate (`GATE`):** Grid-synchronized square or sine-like amplitude gate acts on both the Wet Bus and Bypass Bus, leaving the Dry path and internal delay feedback tails uninterrupted.
7. **Output Mix & Trim:** Equal-power dry/wet crossfade (`dry × cos(θ) + wet × sin(θ)`) summed with the Bypass Bus, followed by `OUTPUT` trim (`-∞` to `+12 dB`) and final safety soft clipper. At `MIX = 0%` with both capture layers set to `IN MIX`, output is bit-identical to input.

---

## 3. Complete Parameter Reference

### Main 3×3 Control Grid
All nine primary controls are bipolar (`0.0` to `1.0`, centre `0.5` = 12 o'clock default).

| Control | Group | Left (`0.0` / `-100%`) | Centre (`0.5` / Default) | Right (`1.0` / `+100%`) |
| :--- | :--- | :--- | :--- | :--- |
| **GRID** | Time | `4 bars` (Sync) / `8000 ms` (MS) | `1/4` note (Sync) / `500 ms` (MS) | `1/64` note (Sync) / `31.25 ms` (MS) |
| **ORBIT** | Time | `250 Hz` central bandpass | `1000 Hz` central bandpass | `4000 Hz` central bandpass (log taper) |
| **COMPLEXITY** | Time | 5 chains active; **highs slower, lows faster** (`Q → 4.0`) | Single central chain active (`Q = 0.3`) | 5 chains active; **highs faster, lows slower** (`Q → 4.0`) |
| **PRESENCE** | Level | Central chain `+3 dB`, outer chains `-9 dB` | Balanced (`0 dB` central / `0 dB` outer) | Central chain `-3 dB`, outer chains `+6 dB` |
| **ENERGY** | Level | `0.10` (`10%`) feedback gain | `0.45` (`45%`) feedback gain | `0.95` (`95%`) feedback + 1-octave lower damping |
| **GATE** | Level | Square-wave wet gate (`2 ms` edges, `>170 dB` depth) | Open (`1.0` unity, bit-identical bypass) | Sine-like wet gate (`46 dB` depth, 1 cycle/Grid) |
| **CHARACTER** | Texture | `100%` Ping-Pong cross-feedback (mono input sum) | Clean digital repeats (analogue stage bypassed) | `2x` oversampled asymmetric saturation + `4.5 kHz` LP |
| **DIFFUSE** | Texture | Low-band (`<400 Hz`) allpass spread + `+2.0 dB` shelf | Flat (`0.000 dB`, `0.0` allpass gain) | High-band (`>400 Hz`) allpass spread + `2.5 kHz` LP |
| **WANDER** | Texture | Slow filter (`±0.25 oct`) & stereo (`±1.5 dB`) drift | Restrained (`4%` timbral drift, `0` timing drift) | Bounded delay walk (`±6 ms`, `≤3 cents/pass` detune) |

### Switches, Capture Engines & Utility Controls

| Parameter ID | Control / Section | Range / States | Default | Notes |
| :--- | :--- | :--- | :--- | :--- |
| `SYNC_MS` | Timing Switch | `Sync` / `MS` | `Sync` | `Sync` uses 17 stepped divisions (including dotted); `MS` is continuous log. |
| `LOOP_ARM` | Loop Panel | `Idle` / `Armed` / `Rec` / `Stopping` / `Play` | `Idle` | Boundary-quantized start/stop; max `4 bars` (`8 s` in MS). |
| `LOOP_SRC` | Loop Panel | `Pre` / `Post` | `Pre` | Captures post-Input trim (`Pre`) or summed delay output (`Post`). |
| `LOOP_CLEAR` | Loop Panel | Momentary Trigger | `Off` | Fades out over `20 ms` and resets Loop to `Idle` from any state. |
| `LOOP_VOL` | Loop Panel | `-∞` to `+6 dB` | `0 dB` | Independent Loop playback gain. |
| `LOOP_FB` | Loop Panel | `0%` to `100%` | `0%` | Convex buffer rewrite (`old × (1 - f) + processed × f`) through `LayerStage`. |
| `LOOP_MIXBYP` | Loop Panel | `In Mix` / `Bypass` | `In Mix` | `Bypass` routes Loop around global `MIX` (`20 ms` crossfade). |
| `HOLD` | Hold Panel | `Off` / `Holding` | `Off` | Retroactively freezes last Grid division; `2 ms` fade-in, `50 ms` release fade. |
| `HOLD_SRC` | Hold Panel | `Pre` / `Post` / `Loop` | `Pre` | Resets running ring count on switch to prevent cross-source splices. |
| `HOLD_LEN` | Hold Panel | `100%` down to `1 ms` | `100%` | Geometric window over end of capture; `10%` (`≥0.5 ms`) overlap crossfade. |
| `HOLD_VOL` | Hold Panel | `-∞` to `+6 dB` | `0 dB` | Independent Hold playback gain. |
| `HOLD_MIXBYP` | Hold Panel | `In Mix` / `Bypass` | `In Mix` | `Bypass` routes Hold around global `MIX` (`20 ms` crossfade). |
| `MIX` | Utility Strip | `0%` to `100%` | `35%` | Equal-power dry/wet blend. |
| `INPUT` | Utility Strip | `-∞` to `+12 dB` | `0 dB` | Input gain before soft clipper. |
| `OUTPUT` | Utility Strip | `-∞` to `+12 dB` | `0 dB` | Final output gain before safety soft clipper. |
| `SEED` | Internal State | Integer (per instance) | Random | Saved in DAW state for deterministic offline renders; buffers reset `Idle` on load. |

---

## 4. Frequency & Timing Matrix (`ORBIT` & `COMPLEXITY`)

### Octave Chain Spacing (`ORBIT` at `1000 Hz` Default)
Filter frequencies scale proportionally across the `250 Hz–4000 Hz` `ORBIT` sweep (clamped at `0.45 × sampleRate`):

| Chain | Centre Freq (`ORBIT = 1 kHz`) | Max Relative Level (`c = 1`) | Timing Ratio (`COMPLEXITY` Left) | Timing Ratio (`COMPLEXITY` Right) |
| :--- | :--- | :--- | :--- | :--- |
| **Tertiary High** | `4000 Hz` | `-8 dB` (fades in `c = 0.5 → 1.0`) | `Grid × 4` | `Grid / 4` |
| **Secondary High** | `2000 Hz` | `-4 dB` (fades in `c = 0.0 → 0.5`) | `Grid × 2` | `Grid / 2` |
| **Central Chain** | `1000 Hz` | `0 dB` (always active) | `Grid × 1` | `Grid × 1` |
| **Secondary Low** | `500 Hz` | `-4 dB` (fades in `c = 0.0 → 0.5`) | `Grid / 2` | `Grid × 2` |
| **Tertiary Low** | `250 Hz` | `-8 dB` (fades in `c = 0.5 → 1.0`) | `Grid / 4` | `Grid × 4` |
