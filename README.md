# Phreaddee Audio Instruments

A collection of five experimental VST3 synthesisers and audio processors built with JUCE 8 for macOS (Apple Silicon `arm64`) and Ableton Live.

Each instrument in the suite explores organic modulation, unpredictable timbral movement, and distinct sonic temperaments—designed for ambient, electronic, and experimental sound design.

---

## The Instruments

| Instrument | Type | Character & Focus |
|---|---|---|
| **Oort** *(Flagship)* | VST3 Instrument / Processor | Nine-engine multi-oscillator synthesiser and live audio processor with frequency-shifted **Metallic** & **Diffuse** delay spaces, CV attenuverters, and 5-channel drift. |
| **Fluxion** | VST3 Audio Effect | Experimental delay processor with organic drift and evolving echo textures. |
| **Driftloom** | VST3 Instrument / Texture Engine | Generative ambient texture and organic modulation instrument. |
| **Caldera** | VST3 Audio Effect | Volcanic saturation, erosion, compaction, and structural distortion processor (`HEAT`, `MASS`, `PRESSURE`, `VENT`). |
| **Aetheris** | VST3 Instrument / Processor | Atmospheric synthesis and spatial harmonic sculpting engine. |

---

## Repository Layout

* **`Oort/`, `Fluxion/`, `Driftloom/`, `Caldera/`, `Aetheris/`** — Complete C++ / JUCE 8 source code, CMake build configurations, embedded fonts, and standalone DSP/host test suites for each plugin.
* **`VST/`** — Pre-packaged release `.zip` archives for each instrument. Every release zip contains:
  * The compiled **`.vst3`** plugin bundle (`arm64`)
  * **`*_User_Guide.md`** — Musician's manual and starting-point patches
  * **`*_Release_Notes.md`** — Feature overview and full parameter/automation map
  * **`*_signal_flow_schematic_BW.pdf`** — Print-ready technical signal flow and control schematic
  * **`README.md`** — Instrument-specific setup and routing notes

---

## Quick Installation (macOS Apple Silicon)

1. **Download & Unzip:** Grab the `.zip` archive for the instrument you want from the **`VST/`** folder and extract it.
2. **Copy the VST3 Plugin:** Move the `.vst3` file into your macOS VST3 plug-ins folder:
   ```text
   /Library/Audio/Plug-Ins/VST3/
   ```
   *(or `~/Library/Audio/Plug-Ins/VST3/` to install for your user account only)*

3. **Clear macOS Gatekeeper Quarantine (if unsigned):**
   If macOS warns that the plugin is damaged or from an unidentified developer, open **Terminal** and clear the quarantine attribute on the installed plugin(s):
   ```bash
   xattr -cr /Library/Audio/Plug-Ins/VST3/Oort.vst3
   ```
   *(Replace `Oort.vst3` with whichever plugin you installed, or run against your VST3 folder.)*

4. **Rescan in Your DAW:** Open **Ableton Live -> Settings -> Plug-Ins** and click **Rescan**.
   * **Audio Effects** (`Fluxion`, `Caldera`, etc.) load onto **Audio** or **MIDI** tracks.
   * **MIDI Instruments** (`Oort`, etc.) load onto **MIDI tracks** (use Ableton's **Audio From** / sidechain routing to process external audio through them).

---

## Building from Source

All plugins build with **CMake** and **Xcode** on Apple Silicon (`arm64`) against **JUCE 8** placed alongside the project folder (`AUDIOPLUGINS/JUCE` next to `AUDIOPLUGINS/<PluginName>`):

```bash
cd <PluginName>
cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build Build --config Debug
```
