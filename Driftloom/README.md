# DRIFTLOOM
**Phreaddee Audio Instruments**

Driftloom is a stereo VST3 audio effect for macOS (Apple Silicon) designed to make digital audio feel like a cherished old recording—warm, tactile, and alive—without making it sound broken.

Rather than relying on static EQ curves, looped noise samples, or predictable LFOs, Driftloom uses bounded, multi-timescale random walks and audio-responsive dynamics that never repeat the exact same pattern twice.

---

## What’s Included in This Release

* **`Driftloom.vst3`** — The compiled VST3 audio effect plugin (Apple Silicon / `arm64`).
* **`Driftloom_User_Guide.md`** — Plain-English musician’s guide, control overview, and 16 starting-point recipes.
* **`Driftloom_Release_Notes.md`** — Full technical breakdown of the signed-off DSP architecture, knob travel curves, and secondary influence matrix.
* **`Driftloom_signal_flow_schematic.pdf`** — Three-page technical schematic covering the audio signal path, control map, and influence strength grid.

---

## Installation (macOS)

1. **Unzip** the downloaded release archive.
2. Copy **`Driftloom.vst3`** into your macOS VST3 plug-ins folder:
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
   xattr -cr /Library/Audio/Plug-Ins/VST3/Driftloom.vst3
   ```
3. Rescan plug-ins in your DAW.

---

## Quick Overview

### The Golden Rule: 12 O’Clock Is Home
When you load Driftloom, all six character controls sit dead centre. **12 o'clock is not off or bypass**—it is Driftloom’s intended resting character, adding immediate warmth, subtle air, and gentle movement out of the box. Turning a knob left or right steers the machine toward a different personality rather than "less" or "more" quality.

### The Six Controls
* **WANDER** — *Movement of the medium:* Speed and pitch drift of the tape transport, from slow, languid waves (left) to lively flutter (right).
* **AGE** — *Condition of the recording:* Shapes tone, transient softness, harmonic saturation, and stereo width, from faded mono warmth (left) to expansive low-end weight (right).
* **DUST** — *Material around the recording:* Synthesised vinyl crackle and pops (left) through whisper-quiet room tone (centre) to continuous tape hiss (right). Automatically gates in silence, or opens fully near either extreme.
* **TREMOR** — *Behaviour of the machine:* Subtle mechanical fluctuations in amplitude, stereo balance, and micro-timing.
* **ECHO** — *Reflections of the recording:* Tape-style reflections from short, intimate slapback and print-through bleed (left) to longer, darkening repeats (right).
* **PACE** — *Movement and feel of time:* Reshapes how the machine leans into your groove—laid back and behind the beat (left) or forward and eager (right).

### Utility Bar
* **INPUT / OUTPUT** — Gain staging trims with gentle soft-clipping.
* **MIX** — Phase-aligned equal-power dry/wet blend (`0%` acts as a latency-compensated bypass).

---

## System Requirements
* **OS:** macOS (Apple Silicon / `arm64`)
* **Format:** VST3 (Stereo In / Stereo Out)
* **Latency:** Reports `32.6 ms` (`1565 samples` at `48 kHz`) for automatic DAW delay compensation.
