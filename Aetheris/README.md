# AETHERIS
**Spatial & Spectral Environment Instrument (`VST3`)**  
*Phreaddee Audio Instruments*

---

### Overview
**Aetheris** is a stereo VST3 audio effect built around **fluid power**. Instead of acting like a static algorithmic room or a rigid modulation pedal, it creates a living spatial environment that breathes—gathering energy, swelling into lush, shimmering width, and slowly releasing back into quiet air.

Designed for macOS (Apple Silicon `arm64`) in Ableton Live, Aetheris operates with **zero samples of latency**, no MIDI dependencies, and no tempo sync. Every control defaults to its designed sweet spot at **12 o’clock**, wrapping your audio in a soft, organic space right on load while scaling from subtle studio dimension up to 25-second near-drone horizons.

---

### What’s in This Release
* `Aetheris.vst3` — Compiled VST3 audio effect plugin (macOS Apple Silicon `arm64`).
* `Aetheris_User_Guide.md` — Musician’s guide covering every control and 16 categorized Quick Starting Points.
* `Aetheris_Release_Notes.md` — Technical DSP architecture, signal flow, and measured parameter specifications.
* `Aetheris_Build_Notes.md` — Iterative engineering log, verification test gate, and performance benchmarks.
* `Aetheris_signal_flow_schematic_BW.pdf` — Three-sheet print-ready black-and-white DSP & control routing schematic.

---

### Controls at a Glance
* **GLOW** *(Top Left)* — Shapes air, high-frequency decay, subtle upper harmonics (`> 3 kHz`), and feed-forward octave shimmer (`> 3 o’clock`).
* **FLOW** *(Top Centre)* — Drives a 4-voice stereo chorus, 6-stage phaser, and upper-range flanger (`> 3 o’clock`).
* **EDGE** *(Top Right)* — Shapes incoming transient attacks (`-12.6 dB` softening to `+9.5 dB` articulation) with dynamic upper-mid fatigue control.
* **BODY** *(Bottom Left)* — Governs low-end decay (`< 450 Hz`), early reflections (`4–16` taps), diffusion density, and `250 Hz` warmth.
* **PHASE** *(Centre Dial)* — Endless morphing dial governing phase alignment and rate wander across all modulation voices.
* **TIDE** *(Bottom Right)* — Sets the depth and pace of the non-repeating 4-stage tidal wave (`Ebb → Rise → Crest → Flow`).
* **LUMINANCE** *(Bottom Left, `0%–100%`)* — 12-band spectral listener driving 3 gliding high-Q formant resonators beside your signal.
* **DISTANCE** *(Bottom Centre)* — Scales room size, pre-delay (`0–60 ms`), decay time (`0.12 s` to `25 s`), and perspective dry pull-back.
* **FRAGMENTS** *(Bottom Right, `0%–100%`)* — Captures and replays Poisson-triggered, band-passed micro-slices (`15–120 ms`) scattered across the stereo field.
* **Utility Strip** — `INPUT` (`-∞` to `+12 dB`), `IN/OUT` level meters, perspective-compensated hybrid `MIX` (`0%–100%`), and `OUTPUT` (`-∞` to `+12 dB`).

---

### macOS Installation (Apple Silicon)
1. Download and unzip the release archive.
2. Copy `Aetheris.vst3` into your system or user VST3 plugins folder:
   * **System-wide:** `/Library/Audio/Plug-Ins/VST3/`
   * **User-only:** `~/Library/Audio/Plug-Ins/VST3/`
3. **Clear macOS Gatekeeper Quarantine:** Because this release is unsigned, macOS may block `Aetheris.vst3` on first scan. Open **Terminal** and run:
   ```bash
   xattr -cr /Library/Audio/Plug-Ins/VST3/Aetheris.vst3
   ```
   *(Or `xattr -cr ~/Library/Audio/Plug-Ins/VST3/Aetheris.vst3` if installed in your user folder.)*
4. Rescan plugins in Ableton Live (or restart your DAW) and load **Aetheris** on any audio or return track.

---

### Building from Source
Requires **CMake**, **Xcode**, and **JUCE 8** located alongside the repository (`../JUCE`).

```bash
cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build Build --config Release
```

---

### Suite Context — Phreaddee Audio Instruments
* **Aetheris** — *Fluid Power* (Spatial & spectral environment)
* **Driftloom** — *Organic Drift* (Tape & pitch instability)
* **Caldera** — *Thermal Pressure* (Multi-band saturation & compression)
* **Fluxion** — *Kinetic Network* (Dynamic multi-tap delay & modulation)
* **Oort** — *Gravitational Field* (Sub-harmonic & spatial gravity)
