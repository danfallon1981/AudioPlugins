# Oort project reference
 
Phreaddee Audio Instruments. Working reference for the Oort VST3, last updated 20 November 2026.
 
## 1. What this project is
 
Oort is a VST3 instrument for Ableton Live on an Apple Silicon Mac. It emulates the first bank of nine algorithms of the VHIKK X Eurorack module: a generator (oscillators) feeding a filter, a VCA and a delay or reverb processor with a frequency shifter in its feedback loop. It also processes audio sent into it, which is the priority. Dan wants evolving, unpredictable, otherworldly manipulation of sounds and melodies, microtonal shifts, and happy accidents. He wants it to become a plugin he reaches for often.
 
- Oort is the flagship of the Phreaddee suite (Fluxion, Oort, Driftloom, Caldera, Aetheris). The manifesto and design plan is a separate file in the project. Oort's suite colour is Phosphor Trace #39FF88, which is also its highlight colour.
 
- Fluxion is a separate, earlier delay VST3 and was a stepping stone. It is not part of Oort.
 
- Oort is an interpretation of documented behaviour, not a clone. There is no firmware. Oort is Dan's own name and design. Do not copy the hardware manual's wording if it is ever released.
 
- Dan is a musician (ambient and electronic) and a front-end developer. He builds in Sublime with CMake and Xcode, with JUCE 8 in the folder next to the project.
 
- Only the first nine algorithms are in scope. Bank 2 notes are kept in section 5 for reference.
 
## 2. How we work
 
- All code is delivered as Oort.zip. Dan unzips it so the layout is AUDIOPLUGINS/JUCE and AUDIOPLUGINS/Oort.
 
- If CMakeLists.txt changed, he deletes the Build folder first. He then types (never pastes) these commands from inside the Oort folder: cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64 and cmake --build Build --config Debug. Pasting multi-line commands caused a stray space and a folder named -B earlier.
 
- In Live he rescans plugins, and removes and re-adds the device after parameters change.
 
- Before delivering, run the tests in section 10 and look at a snapshot of the editor. Report measured numbers, not guesses.
 
- Make design decisions explicit, give the reason, and say what was assumed. Dan often says "push back if it is too much". Do so honestly.
 
- Keep defaults static. A fresh Oort must sound as it did before any new feature, so new features default to off or zero.
 
- Keep replies short, direct, concrete. Give numbers. No filler.
 
- Memory writes in this project must go under the project's own folder.
 
## 3. Files
 
| File | Contents |
| --- | --- |
| CMakeLists.txt | JUCE plugin target, VST3 only, instrument with MIDI input, embeds the fonts |
| Source/PluginProcessor.h, .cpp | Parameters, MIDI, VCA and control signal, drift, routing, state |
| Source/PluginEditor.h, .cpp | The window: look and feel, knobs, buttons, meters, schematic lines |
| Source/DspCommon.h | Shared pieces: delay line, allpass, Hilbert pair, soft limiter, seed patterns, rotation mixer |
| Source/DungeonProcessor.h | The dungeon processor |
| Source/ReflektaProcessor.h | The reflekta processor |
| Source/Generator.h | AnalogPair (A1B1), WaveshapePair (A1B2), ClusterBank (A1B3), SimpleTone, SubOscillator, Adsr, StereoChorus, StereoFilter |
| Resources/ | Montserrat Regular and Bold, and the OFL licence |
| Tests/dsp/ | Standalone DSP tests |
| Tests/host/ | A console app that runs the real plugin class |
 
The DSP headers use only the C++ standard library so they can be tested outside the plugin.
 
## 4. Status of the nine algorithms
 
Algorithm number is (A position minus 1) times 3 plus (B position minus 1), so 0 to 8.
 
| A, B | Generator | Processor | Status |
| --- | --- | --- | --- |
| 1, 1 | 2 analogue-style oscillators | dungeon | built |
| 1, 2 | dynamic waveshaping oscillator pair | reflekta | built |
| 1, 3 | multi-sine cluster bank (6 oscillators) | dungeon | built |
| 2, 1 | 4 oscillator wavetable scanning | dungeon | generator not built |
| 2, 2 | 4 oscillator wavetable scanning | dungeon | generator not built |
| 2, 3 | 4 oscillator wavetable scanning | reflekta | generator not built |
| 3, 1 | 4 oscillator diatonic-quantised cluster scanning | reflekta | generator not built |
| 3, 2 | 4 oscillator cluster scanning | dungeon | generator not built |
| 3, 3 | 4 oscillator cluster scanning | reflekta | generator not built |
 
The processors are already assigned to every position. In unbuilt positions the algorithm oscillators are silent, the processor runs, and the plain tones (sine, square, saw, noise) still work.
 
## 5. Hardware notes (source of truth for unbuilt work)
 
**Architecture.** Oscillators (the generator) go through a filter section, then the VCA, then the processor. The stereo audio inputs are mixed with the generator before the filter. The VCA sits after the filter and before the processor in all of bank 1. Its position is algorithm-dependent in general, for example before the delay, before a diffusion stage, before a distortion stage, or after processing.
 
**Processor.** A delay structure that moves from a delay (distinct, processed repeats) to a reverb (diffused repeats, rising echo density, modulation). Two flavours: dungeon (metallic) and reflekta (diffuse). A frequency shifter sits in the feedback loop. FEED sets the shifter's mix type: counter-clockwise takes the output directly from the shifter, clockwise mixes the shifted signal with the raw delay output for a moving multi-notch effect.
 
**Cluster scanning.** A smooth crossfading scan through sets of frequency and wave pairs. Like a wavetable scan where each wave position has a frequency offset. The offsets differ for every oscillator.
 
**Knobs.** WARP (two kinds of generator cross-modulation, neutral at noon), SPAN (oscillator spread and tuning, neutral at noon), MIX (dry/wet between generator and processor, neutral at noon), FEED (processor feedback, neutral at noon), MORPH (generator timbre scan), SEED (manual randomisation scan: delay taps, frequency and wave offsets, notch spacing), SCAN (randomisation scan of internal timbre and waveform), BASIS (root frequency for all oscillators), TIME (root scaling of delay lengths), FORM (processor structure), FUSE (algorithm-dependent), FIELD (filter centre frequency, neutral at noon), CELL (frequency shift amount).
 
**CV.** MORPH, BASIS, FIELD, TIME and FORM have attenuverters, and their CV is scaled by them. WARP, SPAN, FUSE, CELL, MIX, FEED and SCAN have no attenuverters, and their CV is summed with the panel value. A CV patched into the VCA input is normalled to the five attenuverted inputs. With nothing patched, a small offset is normalled to them so the attenuverters act as fine-tune controls.
 
**Bank 1 algorithm details** (CCW is counter-clockwise, CW is clockwise):
 
- **1,1** WARP: CCW exponential cross-mod, CW ring-mod level. SPAN: modulator tuning offset. MORPH: carrier waveform scan pulse/saw/sine. FUSE: CCW chorus mix, CW filter resonance and shape. SEED: multi-notch filter frequency randomisation and delay tap spacing. SCAN: modulator waveform scan.
 
- **1,2** WARP: CCW modulation index and modulator feedback, CW modulation index and carrier feedback. SPAN: CCW carrier frequency, CW carrier frequency and stereo spread. MORPH: carrier waveform scan. FUSE: CCW delay line audio-rate modulation, CW saturation gain. SEED as 1,1. SCAN: base waveshape set randomisation.
 
- **1,3** WARP: CCW oscillator phase feedback, CW inter-oscillator exponential cross-mod. SPAN: CCW frequency spread, CW frequency and stereo spread. MORPH: cluster scan. FUSE: CCW chorus mix, CW oscillator noise modulation. SEED: cluster pitch offset randomisation and tap spacing. SCAN: inter-oscillator ring-mod mix.
 
- **2,1** WARP: CCW continuous bit depth reduction, CW inter-oscillator exponential cross-mod. SPAN: CCW frequency and waveform spread, CW frequency and stereo spread. MORPH: wavetable scan. FUSE: CCW filter bandpass morph with a parallel sine oscillator, CW chorus mix and filter resonance and shape. SEED: pitch and wave offset randomisation and tap spacing. SCAN: base wavetable set randomisation.
 
- **2,2** As 2,1 except WARP: CCW inter-oscillator phase modulation. FUSE: CCW chorus mix, CW chorus mix and filter resonance.
 
- **2,3** As 2,2 except FUSE: CCW oscillator to allpass and delay line audio-rate modulation, CW individual oscillator wavefold amount.
 
- **3,1** WARP as 2,2. SPAN: bipolar quantised cluster-frequency spread, CW adds stereo spread. MORPH: cluster scan. FUSE: CCW stereo chorus mix, CW saturation mix and gain. SEED: cluster pitch and wave offset randomisation and tap spacing. SCAN: base wavetable set randomisation.
 
- **3,2 and 3,3** As 3,1, with SPAN bipolar (not diatonic-quantised) cluster-frequency spread.
 
**Bank 2 (reference only, one line each).** Filterbank feedback with comb swarm. Granular oscillator cluster with pitch-shifting grain delay. 0 Hz wavetable carrier with diffuse delay. Phase-coupled sine cluster with dispersor delay. Sine drive notch stack. In/harmonic oscillator. Diatonic chord scanning. Sine swarm cluster. New cluster with a new reflekta structure. Bank 2 adds a second FEED and CELL behaviour to each. Ask Dan for the full text if bank 2 work starts.
 
## 6. Signal flow in the plugin
 
- Input volume, with soft clipping.
 
- The generator is added to the input. GEN WAVE chooses ALGO (the selected algorithm's oscillators), sine, square, saw or noise. SUB (a sine one octave below) is added. The ADSR can shape all of it. GEN sets the level.
 
- Chorus (1,1 and 1,3: FUSE counter-clockwise. Off in 1,2).
 
- Filter (FIELD: noon is clean, counter-clockwise closes a low-pass, clockwise closes a high-pass; FUSE clockwise adds resonance and a band-pass shape in 1,1 and unbuilt positions only).
 
- VCA (Open, MIDI, Audio).
 
- Saturation (1,2 only, FUSE clockwise, after the VCA so the VCA sets the drive).
 
- Dungeon and reflekta both run all the time. The selected one is heard through a 30 ms crossfade.
 
- Equal-power MIX between the post-VCA signal (dry) and the processor (wet).
 
- Output volume, with soft clipping.
 
All generator sources also run all the time and are crossfaded, so switching never clicks.
 
## 7. Parameters
 
Knobs are stored as panel positions 0 to 1, with 0.5 at 12 o'clock. Bipolar knobs show -100% to +100%.
 
| ID | Meaning | Default |
| --- | --- | --- |
| WARP, SPAN, FUSE, FIELD, FEED, CELL | bipolar knobs | 0.5 |
| MORPH, SCAN, SEED, FORM | scanning knobs | 0 |
| TIME | delay length scale | 0.5 |
| BASIS | transpose, -24 to +24 semitones | 0.5 |
| MIX | dry/wet, shown as % wet | 0.5 |
| INPUT | -inf to +30 dB, 0 dB at noon | 0 dB |
| OUTPUT | -inf to +12 dB | 0 dB |
| MORPH_CV, BASIS_CV, FIELD_CV, TIME_CV, FORM_CV | attenuverters, noon is zero | 0.5 |
| DRIFT, DRIFT_SPEED | drift depth, speed 0.003 to 0.4 Hz | 0, 0.5 |
| SEL_A, SEL_B | algorithm positions 1 to 3 | 1 |
| VCA_SRC | Open, MIDI, Audio | Open |
| GEN_LEVEL | gain = 0.9 x level squared, shown in dB | 0 (silent) |
| GEN_WAVE | Algo, Sine, Square, Saw, Noise | Algo |
| SUB, ENV_ON | on/off buttons | off |
| ENV_A, ENV_D, ENV_S, ENV_R | attack 0 ms to 20 s, decay and release 1 ms to 60 s, sustain 0 to 100% | 3 ms, 140 ms, 70%, 245 ms |
| SEL_A_1 to SEL_A_3, SEL_B_1 to SEL_B_3, VCA_1 to VCA_3, GEN_WAVE_1 to GEN_WAVE_5 | one on/off button per choice, for key and MIDI mapping | off |
 
The button parameters select their choice, then switch themselves off. A 30 Hz timer in the processor does this, because writing parameters from the audio thread is unsafe. Automate the real choice parameters, not the buttons.
 
## 8. Behaviours and decisions
 
- **MIDI.** Monophonic, last note wins. Until a note is played the pitch is MIDI 48 (130.81 Hz). Ableton labels MIDI 60 as C3.
 
- **CV signal.** The VCA source is the control signal. Open gives a constant 0.1 (fine-tune). MIDI gives a gate envelope (3 ms attack, 250 ms release). Audio gives an input envelope follower times 4, limited to 1 (5 ms and 150 ms). A destination becomes knob plus attenuverter times (CV plus drift), limited to 0 to 1, updated every 32 samples.
 
- **Drift.** Five LFO pairs, one per attenuverted knob, at rate ratios 1.00, 1.31, 0.77, 1.73, 0.57, plus a second wave at 2.31 times the rate at 25% size. Swing is 0.35 times depth squared. Destination scale: MORPH 1, BASIS 0.06, FIELD 1, TIME 0.4, FORM 1. Phases start at zero. Depth 0 gives output identical to no drift.
 
- **Dungeon.** Eight delay lines. Left feeds even lines, right feeds odd. TIME gives 5 ms times 2 to the power of (8 x TIME), so 80 ms at noon and up to 1.3 s. FORM spreads line lengths (ratios 1.00 to 2.03), rotates the lines into each other in three stages, and adds slow modulation of up to 1.5 ms. FEED at noon is no feedback. Feedback is 0.97 x |FEED| to the power 0.75. CCW feeds back the shifted signal, CW feeds back half shifted and half raw. CELL is +/-1000 Hz on a cubic curve. Damping at 8 kHz is in the feedback path only, so the first echo stays bright. SEED scans 40 sets of random length factors (+/-50%), and set 0 is neutral. At FORM 0 the first echo is exactly the TIME value at unity level.
 
- **Reflekta.** Same skeleton, plus two allpass diffusers per line inside the loop (gain 0.72 x FORM), damping at 5 kHz, TIME 4 ms to 1 s, line ratios 1.00 to 1.97, and audio-rate delay modulation of up to 2 ms.
 
- **Frequency shifter.** An 8-pole allpass Hilbert pair (Niemitalo coefficients). Chain A runs one sample late, and positive shift is A x cos + B x sin. Image rejection is at least 44 dB.
 
- **1,1 AnalogPair.** Carrier and modulator. WARP CCW is exponential cross-mod (up to 3 octaves), CW is ring-mod level. SPAN is squared-law, up to 24 semitones. Waveforms scan pulse, saw, sine with PolyBLEP.
 
- **1,2 WaveshapePair.** Sine modulator phase-modulates a carrier shaped by 16 harmonics (Chebyshev second kind, sine series). WARP sets index up to 8 radians, with modulator feedback CCW and carrier feedback CW. SPAN CW detunes left and right by up to 40 cents each. MORPH scans four shapes, SCAN steps through 24 random sets (set 0 is saw-like, square-like, bright). Each shape is normalised by its measured peak. The modulator drives the reflekta's audio-rate modulation.
 
- **1,3 ClusterBank.** Six sines. MORPH scans four tunings (near-unison, open stack 0/7/12/14/19/24, minor stack 0/3/7/10/14/17, quarter-tone cluster). SPAN CCW closes the cluster, CW opens it to 3 times and spreads it in stereo. SEED adds up to +/-5 semitones per oscillator. WARP CCW is phase feedback, CW is each oscillator bending the next. SCAN blends in ring modulation. FUSE CW is per-oscillator filtered noise on pitch. Start phases use golden-ratio spacing, because evenly spaced phases cancel to silence when the cluster closes to one pitch.
 
- **ADSR.** Off by default, otherwise the drone would stop when no key is held. A new note restarts the attack from the current level. It runs constantly, so switching it on mid-note picks up the envelope. Attack has a 0.5 ms floor to avoid clicks.
 
- **Soft clip.** Linear up to 0.7, then tanh up to 1.0.
 
- **Algorithm label.** Shows "[generator not built yet]" only for unbuilt positions with GEN WAVE on ALGO.
 
## 9. Window
 
Size 980 by 710. Colours: background #16181D, highlight #39FF88, CV blue #7AA2E0, panel #22252C, outline #3A3E48. Montserrat Regular and Bold are compiled in. The title reads "Oort".
 
- Header: A and B button strips, the VCA strip, and the algorithm name. A dotted line runs from the VCA strip down the right side to the CV bus.
 
- Left block: MORPH, BASIS, FIELD, TIME, FORM, each with a small blue attenuverter knob. "CV" is written once on the bus. Below that: GEN, the GEN WAVE strip, SUB, the envelope picture and ADSR button, A/D/S/R knobs, SPEED, DRIFT. Then INPUT, the two meters, OUTPUT.
 
- Right of the dotted line, two columns: WARP and SPAN, MIX and FEED, FUSE and CELL, SEED and SCAN.
 
- Lines: thick green is the audio path (INPUT to OUTPUT, with GEN joining and the caption FILTER > VCA > PROCESSOR). Thin dotted blue is control (VCA source and DRIFT onto the CV bus). Thin solid blue is one control feeding another (SPEED into DRIFT).
 
- Bipolar knobs fill their arc outward from noon and have a tick at noon. Value boxes have no fill until clicked. setSize must be the last call in the editor constructor.
 
- Dan decided to keep this grid. A full signal-flow layout was mocked up and not chosen. Later, once Oort is complete, he wants schematic data sheets explaining every function.
 
## 10. Tests
 
See Tests/README.md. Standalone DSP tests (Tests/dsp) cover each generator, both processors, the ADSR and sub. The host (Tests/host) runs the real processor with MIDI and audio and has about 40 lettered checks plus three extra modes: snapshot (renders the editor to a PNG), notes (settled level of every note) and fixes. Full builds exceed a 300 second command limit, so run them detached and poll. If a build dies partway, rerun the same command.
 
## 11. Lessons
 
- JUCE 8 needs FontOptions for fonts. Slider attachments overwrite any text functions set on the slider, so set them on the parameter.
 
- In an instrument VST3 in Live, "Audio From" arrives on the main input bus (bus 0). The sidechain bus stays off.
 
- JUCE's dashed-stroke routine joins separate sub-paths with a stray chord. Draw dotted lines by hand.
 
- Keep long builds and any test that needs a window or a timer on the message thread.
 
- Look at a rendered snapshot before saying a layout works.
 
## 12. Known edge cases
 
- **Comb filter dips.** A held note mixed 50/50 with a delayed copy cancels when the note's frequency times the delay time is near a half-number. At the default TIME (80 ms) this affects MIDI 62 and 71 (D3 and B3 in Ableton), and also 48, 51, 80 and 82 less deeply. They settle at about 3% to 5% of full level. MIX away from 50% (44% at 30% or 70%), a raised FORM, or a drifting TIME all help. Changing TIME only moves the dips to other notes. Dan chose to leave this. A fix exists if it becomes a problem: slow automatic movement of the delay time at low FORM, at the cost of a slightly less clean echo.
 
- **Aliasing.** Oscillators are not oversampled, so heavy cross-modulation at high pitch aliases. Oversampling is the fix if it bothers Dan.
 
## 13. Next steps
 
- Build the four-oscillator wavetable generator for 2,1, 2,2 and 2,3. One generator covers three positions.
 
- Build the four-oscillator cluster-scanning generator for 3,1, 3,2 and 3,3, with the diatonic-quantised variant for 3,1.
 
- Decide the SEED notch behaviour. SEED currently only spaces delay taps and retunes the clusters.
 
- Let each algorithm place its VCA differently. It is currently always before the processor.
 
- Possible later: oversampling, a resizable window, an AU build (VST3 only now), presets, a bars-synced drift, more sub options, other CV sources such as mod wheel, and the schematic data sheets.
 
- Google Drive is not connected yet, so files move by hand.
