# FLUXION
**Phreaddee Audio Instruments**

Fluxion is a stereo VST3 kinetic delay and live-capture instrument for macOS (Apple Silicon). Built around the temperament of **tethered chaos**, it combines five octave-spaced delay chains, rhythmic wet-bus gating, organic feedback drift, and independent **Loop** and **Hold** capture engines—allowing audio to branch into complex rhythmic textures while keeping a recognizable link to the source and a clear way back.

---

## What’s Included in This Release

* **`Fluxion.vst3`** — The compiled VST3 audio effect plugin (macOS Apple Silicon / `arm64`).
* **`Fluxion_User_Guide.md`** — Plain-English musician’s guide covering all nine main controls, the Loop and Hold capture panels, and 16 starting-point recipes.
* **`Fluxion_Build_Notes.md`** — Engineering log, C++ architecture breakdown, iterative build milestones, and verification benchmarks.
* **`Fluxion_Release_Notes.md`** — Complete as-built DSP reference, signal flow specification, parameter tables, and octave timing matrix.

---

## Installation (macOS)

1. **Unzip** the downloaded release archive.
2. Copy **`Fluxion.vst3`** into your macOS VST3 plug-ins folder:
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
   xattr -cr /Library/Audio/Plug-Ins/VST3/Fluxion.vst3
   ```
3. Rescan plug-ins in your DAW.

---

## Quick Overview

### The Golden Rule: 12 O’Clock Is Home
When you load Fluxion, all nine main controls sit dead centre. **12 o'clock is not off**—it provides an immediate, clean, playable quarter-note delay (`1000 Hz` focus, `45%` feedback, `35%` wet). Turning any bipolar knob left or right steers the circuit toward a distinct physical behaviour rather than simply adding "less" or "more" of one effect.

### The Nine Main Controls
* **Time Row (`GRID`, `ORBIT`, `COMPLEXITY`):** Sets rhythmic pulse (`4 bars` to `1/64` in `SYNC`, or `8 s` to `31.25 ms` in `MS`), tonal centre (`250 Hz` to `4 kHz`), and up to five octave-spaced delay chains with reversible timing ratios.
* **Level Row (`PRESENCE`, `ENERGY`, `GATE`):** Balances the central delay against outer octave branches, controls feedback regeneration (`10%` to `95%`), and slices or swells the wet signal in time with the Grid without interrupting dry audio or feedback tails.
* **Texture Row (`CHARACTER`, `DIFFUSE`, `WANDER`):** Morphs repeats from clean to stereo ping-pong (left) or oversampled analogue saturation (right), smears highs or lows progressively per repeat, and adds bounded organic drift strictly inside the feedback paths.

### Loop & Hold Capture Engines
* **LOOP:** Grid-quantised phrase looper (up to `4 bars` / `8 s`) with `PRE`/`POST` capture, regenerative feedback through `CHARACTER` and `DIFFUSE`, and a **Mix Bypass** switch so loops can keep playing even at `0%` delay mix.
* **HOLD:** Retroactive instant capture that freezes the last Grid division on press, with a non-destructive **Length** window (`100%` down to `1 ms`) for live stutters, pitched buzzes, and granular textures.

---

## System Requirements
* **OS:** macOS (Apple Silicon / `arm64`)
* **Format:** VST3 (Stereo In / Stereo Out, Zero Latency)
