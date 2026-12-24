# Oort — Phreaddee Audio Instruments

**Oort** is a VST3 synthesiser and experimental sound processor for macOS (Apple Silicon `arm64`), serving as the flagship instrument of the **Phreaddee Audio Instruments** suite (*Fluxion*, *Oort*, *Driftloom*, *Caldera*, *Aetheris*).

Inspired by the unpredictable spirit of modular Eurorack systems, Oort combines nine distinct multi-oscillator engines with two frequency-shifted delay/reverb spaces (**Metallic Delay** and **Diffuse Delay**), an envelope-following CV attenuverter matrix, and five-channel irrational-ratio LFO drift. It functions both as a standalone MIDI drone/melodic synthesiser and as a real-time audio processor.

---

## Bundle Contents

* `Oort.vst3` — Universal/Apple Silicon VST3 instrument plugin (`arm64`)
* `Oort_User_Guide.md` — Complete musician's manual and 16 categorised starting-point patches
* `Oort_Release_Notes.md` — v1.0 feature overview and full parameter/ID reference
* `Oort_Build_Notes.md` — DSP architecture, build instructions, and test verification notes
* `Oort_signal_flow_schematic_BW.pdf` — Print-ready three-sheet technical signal flow and engine matrix schematic

---

## macOS Installation

1. **Copy the Plugin:** Move `Oort.vst3` into your system or user VST3 directory:
   ```text
   /Library/Audio/Plug-Ins/VST3/
   ```
   *(or `~/Library/Audio/Plug-Ins/VST3/` for the current user only)*

2. **Clear macOS Gatekeeper Quarantine (if unsigned):**
   If macOS reports that `Oort.vst3` is damaged or from an unidentified developer, open **Terminal** and run:
   ```bash
   xattr -cr /Library/Audio/Plug-Ins/VST3/Oort.vst3
   ```

3. **Rescan in Ableton Live:** Open **Settings -> Plug-Ins** and click **Rescan** so `Oort` appears under **VST3 -> Phreaddee Audio Instruments**.

---

## Ableton Live Setup (MIDI Track & Audio Processing)

* **MIDI & Standalone Drone Mode:** Because Oort is a VST3 instrument with MIDI input, load it onto a **MIDI track**. By default, `ADSR` is **Off** so Oort drones immediately when `GEN` is raised; toggle `ADSR` **On** to play notes via MIDI.
* **Processing External Audio:** To process audio from another track through Oort's filters, VCA, and frequency-shifted delay spaces, route that track's **Audio To** (or Oort's **Audio From** / sidechain input) into Oort's MIDI track and set monitoring to **In** or **Auto**.

---

## Building from Source (macOS Apple Silicon)

Place `JUCE` (`8.0.4+`) and `Oort` side-by-side (`AUDIOPLUGINS/JUCE` and `AUDIOPLUGINS/Oort`), then run from inside the `Oort` directory:

```bash
cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build Build --config Debug
```
