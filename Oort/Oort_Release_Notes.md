# Oort — Release Notes (v1.0)
*Phreaddee Audio Instruments | Flagship Synthesizer & Audio Processor*
*Build Date: 24 December 2026 | Format: VST3 Instrument (macOS Apple Silicon `arm64`)*

---

## Overview
**Oort v1.0** marks the completion of the flagship instrument in the **Phreaddee Audio Instruments** five-plugin suite (*Fluxion*, *Oort*, *Driftloom*, *Caldera*, *Aetheris*). Inspired by experimental modular Eurorack synthesis, Oort combines nine distinct multi-oscillator engines with two frequency-shifted delay/reverb spaces, an envelope-following CV bus, and five-channel organic LFO drift—functioning equally as a standalone MIDI drone/melodic synth and a live external audio processor.

---

## Key Features in v1.0

### 1. Complete Nine-Engine Synthesis & Processing Matrix (`A1–3` x `B1–3`)
* **Bank A1 (Analogue, Waveshaping & Sine Clusters):**
  * `1,1` **Dual Analogue Pair:** PolyBLEP pulse/saw/sine morphing, exponential cross-modulation, ring modulation, and resonant filtering feeding the **Metallic Delay**.
  * `1,2` **Dynamic Waveshaping Pair:** 16-harmonic Chebyshev waveshaping with phase modulation, bidirectional carrier/modulator feedback, and audio-rate delay modulation feeding the **Diffuse Delay**.
  * `1,3` **6-Voice Sine Cluster:** Golden-ratio phase-spaced sine bank with interval morphing, phase feedback, inter-oscillator ring mod, and pitch noise modulation feeding the **Metallic Delay**.
* **Bank A2 (Wavetable Scanning & Nonlinear Shapers):**
  * `2,1` **Wavetable + Bit-Crush:** 4-voice morphing wavetable engine (25 harmonic rows x 8 shapes) with continuous `16-bit` to `2-bit` reduction, parallel root sine blend, and band-pass filter morphing feeding the **Metallic Delay**.
  * `2,2` **Wavetable + Phase Mod:** 4-voice wavetable scanner with inter-oscillator phase modulation, exponential cross-mod, and stereo chorus feeding the **Metallic Delay**.
  * `2,3` **Wavetable + Wavefold:** 4-voice wavetable scanner with per-oscillator wavefolding and audio-rate delay modulation feeding the **Diffuse Delay**.
* **Bank A3 (Chord & Interval Cluster Scanning):**
  * `3,1` **Scale-Locked Cluster Scan:** 4-voice chord/interval scanner quantised to a major scale with smooth `15 ms` pitch glides, stereo chorus, and post-VCA saturation feeding the **Diffuse Delay**.
  * `3,2` **Free Cluster Scan (Metallic):** Unquantised microtonal chord and harmonic interval scanning feeding the **Metallic Delay**.
  * `3,3` **Free Cluster Scan (Diffuse):** Unquantised microtonal chord and harmonic interval scanning feeding the **Diffuse Delay**.

### 2. Dual Frequency-Shifted Delay & Reverb Spaces
* **Metallic Delay (`Dungeon`) & Diffuse Delay (`Reflekta`):** Seamless 8-line delay topologies that morph continuously from crisp rhythmic echoes (`DIFFUSE` `0%`) into dense, modulated reverb washes (`DIFFUSE` `100%`).
* **In-Loop Hilbert Frequency Shifter:** `+/-1000 Hz` frequency shifting (`SKEW`) placed directly inside the feedback loop (`>= 44 dB` image rejection). Negative `FEEDBACK` spirals repeats continuously in pitch; positive `FEEDBACK` blends shifted and unshifted taps for moving multi-notch comb filtering.
* **Clickless Engine & Waveform Switching:** All 9 engines, 5 generator waveforms (`Algo`, `Sine`, `Square`, `Saw`, `Noise`), and both delay spaces run continuously in parallel with `30 ms` crossfades.

### 3. CV Attenuverter Matrix & Multi-Rate Drift
* **Triple-Mode VCA & Control Bus (`Open / MIDI / Audio`):** Supports continuous hands-free droning (`Open` with built-in `+0.1` fine-tune offset), MIDI gate triggering (`MIDI`), and real-time external audio envelope following (`Audio`).
* **Five Unlabelled CV Attenuverters:** Bipolar modulation scaling for `TIMBRE`, `TUNE`, `SHADE`, `TIME`, and `DIFFUSE`.
* **Organic Drift (`SPEED` & `DRIFT`):** Five irrational-ratio LFO pairs add subtle, non-syncing movement across the modulation bus.

### 4. Redesigned Panel & DAW Integration
* **Final Panel Ergonomics (`980 x 710 px`):** Dark obsidian palette (`#16181D`), CV blue modulation routing (`#7AA2E0`), and Phosphor Trace (`#39FF88`) suite accents with a 22-step inner border glow.
* **Dedicated Automation & MIDI Mapping:** All parameter IDs remain backwards-compatible with early development builds, and every selector strip exposes momentary trigger parameters for hardware MIDI mapping in Ableton Live.

---

## Complete Parameter & Control Reference

| Panel Label | Parameter ID | Range / Options | Default | Function |
|---|---|---|---|---|
| **A / B Strips** | `SEL_A`, `SEL_B` | `1 – 3`, `1 – 3` | `1, 1` | Selects active synthesis/processing engine (`0–8`) |
| **VCA Strip** | `VCA_SRC` | `Open`, `MIDI`, `Audio` | `Open` | VCA gate mode & CV bus control source |
| **TIMBRE** | `MORPH` | `0% – 100%` | `0%` | Generator waveform, harmonic, or cluster scan |
| **TUNE** | `BASIS` | `-24 to +24 st` | `0 st` (`0.5`) | Master oscillator transposition |
| **SHADE** | `FIELD` | `-100% to +100%` | `0%` (`0.5`) | Bipolar filter (LPF CCW, clean noon, HPF CW) |
| **TIME** | `TIME` | `4 ms – 1.3 s` | `64–80 ms` (`0.5`) | Core delay line length scaling |
| **DIFFUSE** | `FORM` | `0% – 100%` | `0%` | Delay echo-to-reverb diffusion structure |
| **CV Knobs (x5)** | `MORPH_CV` .. `FORM_CV` | `-100% to +100%` | `0%` (`0.5`) | Bipolar attenuverters for CV + Drift bus |
| **MODULATE** | `WARP` | `-100% to +100%` | `0%` (`0.5`) | Engine-specific cross-mod, PM, or bit-crush |
| **SPREAD** | `SPAN` | `-100% to +100%` | `0%` (`0.5`) | Oscillator interval spread, detune & stereo pan |
| **MIX** | `MIX` | `0% – 100%` | `50%` (`0.5`) | Equal-power dry/wet balance |
| **FEEDBACK** | `FEED` | `-100% to +100%` | `0%` (`0.5`) | Shifted-only feedback (CCW) vs. notch blend (CW) |
| **TEXTURE** | `FUSE` | `-100% to +100%` | `0%` (`0.5`) | Engine-specific chorus, drive, fold, or resonance |
| **SKEW** | `CELL` | `-1000 to +1000 Hz` | `0 Hz` (`0.5`) | In-loop Hilbert frequency shift |
| **SEED** | `SEED` | `0% – 100%` | `0%` | Scans 40 repeatable delay tap & tuning sets |
| **MUTATE** | `SCAN` | `0% – 100%` | `0%` | Scans 24–25 internal harmonic/wavetable sets |
| **GEN** | `GEN_LEVEL` | `-inf to 0 dB` | Silent (`0`) | Internal oscillator generator output level |
| **GEN WAVE** | `GEN_WAVE` | `Algo, Sine, Square, Saw, Noise` | `Algo` | Selects engine oscillators or plain test tones |
| **SUB / ADSR** | `SUB`, `ENV_ON` | `Off / On` | `Off` | Sub-octave sine toggle & envelope activation |
| **A, D, S, R** | `ENV_A` .. `ENV_R` | `0 ms–20 s` / `1 ms–60 s` / `%` | `3ms/140ms/70%/245ms` | Envelope attack, decay, sustain, release |
| **DRIFT / SPEED** | `DRIFT`, `DRIFT_SPEED` | `0–100%` / `0.003–0.4 Hz` | `0%` / `0.5` | Multi-LFO drift depth and base rate |
| **INPUT / OUTPUT**| `INPUT`, `OUTPUT` | `-inf to +30 dB` / `+12 dB` | `0 dB` / `0 dB` | Input/output gain staging with soft-clipping |

---

## DAW Setup Note (Ableton Live)
* **Track Type:** Load **Oort** onto a **MIDI track** (Oort is a VST3 instrument with MIDI input).
* **Audio Processing:** To process external audio from another track, set that track's **Audio To** (or Oort's **Audio From** / sidechain routing) to Oort's MIDI track and monitor incoming audio.
