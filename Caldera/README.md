# CALDERA
**Phreaddee Audio Instruments**

Caldera is a stereo VST3 audio effect for macOS (Apple Silicon) built around **controlled power**—a nonlinear sound-shaping instrument combining tape-style saturation, three-band low-end reshaping, compression, wavefolding, hard clipping, and an emergent parallel bit-reduction layer.

At ordinary settings, Caldera acts like a warm, tasteful tape saturator. When pushed deliberately, it roars—letting three primary forces interact inside a triangle while a central valve decides how fiercely the cauldron boils over.

---

## What’s Included in This Release

* **`Caldera.vst3`** — The compiled VST3 audio effect plugin (Apple Silicon / `arm64`).
* **`Caldera_User_Guide.md`** — Plain-English musician’s guide, triangle control overview, and 16 starting-point recipes.
* **`Caldera_Release_Notes.md`** — Full technical breakdown of the signed-off DSP architecture, knob travel curves, 3D makeup table, and 12-hook influence matrix.
* **`Caldera_signal_flow_schematic.pdf`** — Technical schematic covering the zero-latency audio signal path, control map, and influence matrix.

---

## Installation (macOS)

1. **Unzip** the downloaded release archive.
2. Copy **`Caldera.vst3`** into your macOS VST3 plug-ins folder:
   * **System-wide (Recommended):** `/Library/Audio/Plug-Ins/VST3`
   * **Current user only:** `~/Library/Audio/Plug-Ins/VST3`
   *(Tip: In Finder, press `Cmd + Shift + G` and paste either path to jump straight to the folder.)*
3. **Rescan plug-ins** in your DAW (in Ableton Live: **Settings → Plug-Ins → Rescan**).

### Troubleshooting: macOS Security / Gatekeeper Warning
Because this release is distributed directly via GitHub without an Apple Developer notarisation signature, macOS may block the `.vst3` bundle on first scan with a message saying the file *"cannot be opened because the developer cannot be verified"* or *"is damaged."*

To clear the quarantine flag:
1. Open **Terminal**.
2. Run the following command (adjust the path if you placed it in your user `~/Library` folder):
   ```bash
   xattr -cr /Library/Audio/Plug-Ins/VST3/Caldera.vst3
   ```
3. Rescan plug-ins in your DAW.

---

## Quick Overview

### The Golden Rule: 12 O’Clock Is Simmer
When you load Caldera, all four triangle controls sit dead centre. **12 o'clock is not off or bypass**—it is **Simmer**, Caldera’s resting character, adding hot, rounded tape saturation and gentle peak glue right out of the box. Turning any knob left or right steers the machine toward a different physical behaviour rather than "less" or "more" of one effect.

### The Triangle Controls
* **HEAT (Top)** — *Harmonic character:* Unstable, wandering three-band grit in **Fracture** (left) through warm **Simmer** (centre) to dense, incandescent harmonics in **Combustion** (right).
* **MASS (Bottom Left)** — *Weight and substance:* Dynamic low-end dipping and crisp upper exposure in **Erosion** (left) to heavy, mono-focused sub weight and low-mid punch in **Compaction** (right).
* **PRESSURE (Bottom Right)** — *Response to force:* Pinched transients and inward wavefolding in **Implosion** (left) to sharp transient punch and asymmetric hard clipping in **Rupture** (right).
* **VENT (Centre)** — *How fiercely the forces interact:* Keeps the cauldron at a stable simmer when centred (`0%`), or opens the parallel digital **Redux** layer and scales the 12 hidden interactions as you turn it left (pre-Heat raw tap) or right (post-Heat dense tap).

### Utility Bar
* **INPUT / OUTPUT** — Gain staging trims (`-∞` to `+24 dB` input, `-∞` to `+12 dB` output) with soft-clipping and a speaker-safe output ceiling that lowers smoothly to `-3 dBFS` as Redux opens.
* **MIX** — Phase-coherent linear dry/wet blend (`0%` acts as a pure, zero-latency bypass).

---

## System Requirements
* **OS:** macOS (Apple Silicon / `arm64`)
* **Format:** VST3 (Stereo In / Stereo Out)
* **Latency:** `0 samples` (`0.0 ms` zero-latency processing)
