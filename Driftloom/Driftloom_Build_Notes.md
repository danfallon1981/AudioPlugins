# Driftloom — Build Notes & Engineering Process

**Phreaddee Audio Instruments**  
Working engineering reference for the Driftloom VST3, drafted 21 November 2026 from the Driftloom initial concepts document and the suite manifesto. Updated 28 November 2026 after Dan tested the whole build in Live and signed it off.

Oort's reference records built code. Driftloom's six controls, MIX and the influence matrix are now built, and every item below carries a basis tag so you can see what is built, what was suggested, and what is still open:
* **Concept:** The concepts document or manifesto says it.
* **Agreed:** Dan has decided it. Dan tested the whole build in Live and signed off the design on 28 November 2026, so everything that was tagged Proposed is now Agreed.
* **Open:** Undecided.
* **Built:** It is in the code and has passed its tests.

---

## 1. What This Project Is
* **Product Definition:** Driftloom is a VST3 audio effect for Ableton Live on an Apple Silicon Mac. It should make a sound feel like a cherished old recording without making it feel broken. `[Concept]`
* **Core Interface:** It has six bipolar character controls: `WANDER`, `AGE`, `DUST`, `TREMOR`, `ECHO`, `PACE`. Each covers a territory, not a single parameter. `[Concept]`
* **12 O'Clock Philosophy:** 12 o'clock is not off or bypass. It is the intended natural character, so a fresh instance is useful with all six controls centred. `[Concept]`
* **Temperament:** Gentle imperfection. Unpredictability stays bounded, familiar and affectionate. It stretches but never snaps. `[Concept]`
* **Suite Colour:** Vintage Ochre `#D99B26`, which is also its accent colour. `[Concept]`
* **Suite Role:** Second in the suggested build order and where the shared organic modulation toolkit gets developed. `[Concept]`
* **Routing Format:** An effect, not an instrument: stereo in, stereo out, no MIDI. Oort is an instrument because it generates tones. Driftloom does not. `[Agreed]`
* **Toolchain:** Same toolchain as Oort: Sublime, CMake, Xcode, JUCE 8 in the folder next to the project. `[Agreed, carried over]`
* **Design Origin:** An original design from the concepts document, not a model of one real machine.

---

## 2. How We Work
Carried over from Oort. `[Agreed]`
* **Delivery & Layout:** All code is delivered as `Driftloom.zip`. Dan unzips it so the layout is `AUDIOPLUGINS/JUCE` and `AUDIOPLUGINS/Driftloom`.
* **Build Commands:** If `CMakeLists.txt` changed, delete the `Build` folder first, then type (never paste) from inside the `Driftloom` folder:
  ```bash
  cmake -B Build -G Xcode -DCMAKE_OSX_ARCHITECTURES=arm64
  cmake --build Build --config Debug
  ```
* **DAW Reloading:** In Live, rescan plugins, and remove and re-add the device after parameters change.
* **Verification Gate:** Before delivering, run the tests in Section 8 and render an editor snapshot. Report measured numbers.
* **Communication:** State design decisions, the reason, and the assumptions. Push back when something is too busy or risky.
* **Defaults Rule (Adapted):** Oort's rule is that new features default to off. Driftloom's six defaults are the designed sound at `0.5`, so once agreed they are fixed. Any later feature must default to zero contribution, so the centre sound does not change between versions. The centre sound is measured in every release.
* **Memory:** Memory writes in this project go under the project's own folder.

---

## 3. Project File Layout
Agreed layout. DSP headers use only the C++ standard library so they can be tested outside the plugin, as in Oort.

| File | Contents |
| :--- | :--- |
| `CMakeLists.txt` | JUCE plugin target, VST3 only, effect, stereo bus. Fonts return with the real window |
| `Source/PluginProcessor.h, .cpp` | Parameters, control-rate update, routing, state, seed |
| `Source/PluginEditor.h, .cpp` | Window, look and feel, knobs, meters (built) |
| `Source/DspCommon.h` | Delay line and soft clip, copied unchanged from Oort. Allpass and the rest are copied when a module needs them |
| `Source/OrganicMod.h` | Shared toolkit: bounded random walks, multi-timescale sources, audio-responsive sources |
| `Source/Wander.h` | Wander: motion model and stereo varispeed delay (built). `Source/Tremor.h` holds Tremor (built) |
| `Source/Age.h` | Tone, 2x oversampled saturation, transient softening, width (built) |
| `Source/Echo.h` | Tape-style delay with degrading feedback (built) |
| `Source/Dust.h` | Crackle, pops, ticks, hiss, activity gate (built) |
| `Source/Pace.h` | Settings that change how movement and repeats relate in time, plus the movement echo and movement grain used by two influence relationships (built) |
| `Source/Influence.h` | The 12 directional secondary relationships (built, all twelve hooked up) |
| `Resources/` | Montserrat Regular and Bold, OFL licence (same as Oort) |
| `Tests/dsp/`, `Tests/host/` | Standalone DSP tests and a host that runs the real plugin class |

---

## 4. Module Status
Built and tested: the plugin shell, `MIX`, `WANDER`, `TREMOR`, `AGE`, `ECHO`, `DUST`, `PACE`, the influence matrix (all twelve relationships, finished on 28 November 2026), and the first parts of the `OrganicMod` toolkit. All twelve relationships have been auditioned in Live and work as expected. Dan signed off the design and the Pace variables on 28 November 2026. Everything else is concept only.

| Module | Basis | Status |
| :--- | :--- | :--- |
| OrganicMod toolkit | Manifesto section 3 and 7 | Partly built: random sources, bounded walk, multi-timescale, envelope follower. Poisson events and slew come with Dust and Pace |
| Wander | Concepts doc | Built and tested |
| Tremor | Concepts doc | Built and tested |
| Age | Concepts doc | Built and tested |
| Dust | Concepts doc | Built and tested |
| Echo | Concepts doc | Built and tested |
| Pace | Concepts doc | Built and tested |
| Influence matrix | Concepts doc | Built, all twelve relationships wired, tested and signed off after listening |
| Editor | Concepts doc layout | Built, signed off by Dan on 28 November 2026 |

---

## 5. Organic Motion Toolkit (`OrganicMod.h`)
The manifesto asks Driftloom to prove the shared toolkit. Contents of `OrganicMod.h` (standard library only):
* **Bounded random walk:** Ornstein-Uhlenbeck style mean reversion plus a soft limit (`tanh`), so it wanders and cannot run away. Parameters are time constant, depth and bound.
* **Multi-timescale source:** Sums two or three walks at different time constants.
* **Audio-responsive source:** Envelope follower with separate attack and release, as Oort's audio CV (5 ms and 150 ms).
* **Poisson event source:** For crackle and ticks, with a seedable generator.
* **Asymmetric slew:** Used by Pace.
* Every source uses seconds, not samples, for its constants, and takes a seed.

**Built so far:** `Rng` (SplitMix64, repeatable for a seed), `OrnsteinUhlenbeck`, `BoundedWalk`, `MultiTimescale`, `EnvelopeFollower`, `PoissonEvents` and `AsymmetricSlew`, with nine passing tests in `Tests/dsp/organicmod_test.cpp`. Each instrument decides how its sources are bounded, accumulated and recovered. The toolkit provides parts, not a personality.

---

## 6. Window & UI Architecture
Agreed. Dan approved the layout before the code was written and signed off the built window on 28 November 2026 after testing it in Live. The layout is fixed unless Dan asks for a change.
* **Grid Layout:** A 3 by 2 grid. Top row: `WANDER`, `AGE`, `DUST`. Bottom row: `TREMOR`, `ECHO`, `PACE`. The grid separates controls with overlapping territory: Age and Echo sit in the middle, Dust apart from Tremor, Wander apart from Pace.
* **Colours & Chrome:** Same neutral base as Oort (background `#16181D`, panel `#22252C`, outline `#3A3E48`) so the family looks related, with Vintage Ochre `#D99B26` as the accent. Built. The title, border and glow copy Oort's code: 40 pt Montserrat Bold, tracking -75, and a 2 pixel border with a 22-step fade. The meters run ochre, then burnt orange above -12 dBFS, then red above -3 dBFS.
* **Typography & Controls:** Montserrat Regular and Bold compiled in, as Oort. Bipolar fill outward from centre, tick at 12 o'clock, value boxes with no fill until clicked.
* **Utility Strip:** `INPUT`, the `IN` and `OUT` meters, `MIX` and `OUTPUT` along the bottom, inside a grey box like Oort's grouped controls. `MIX` sits with the in/out controls, outside the six character controls. Built: `INPUT` at the left, the meters, then `MIX` and `OUTPUT` at the right. They are not aligned to the three grid columns above.
* **Secondary Influence Line Work:** Secondary influences are never labelled or measured. Dan agreed to simple, subtle line work that alludes to a connection without stating it: faint ochre hairlines at about 20% opacity joining neighbouring knobs, drawn by hand and static. Built at 22% opacity, 1 pixel wide, with a small dot at each end. The six links `WANDER-TREMOR`, `TREMOR-ECHO`, `ECHO-PACE`, `PACE-DUST`, `DUST-AGE` and `AGE-WANDER` trace the outer edge of the 3 by 2 grid.
* **Window Dimensions:** `680` by `600`, set after a snapshot. Built. `setSize` is the last call in the editor constructor.

---

## 7. Sample Rate, Stability & Recall
* **Sample Rates:** All time constants are defined in seconds and work from 44.1 to 96 kHz.
* **Smoothing:** Smooth every parameter. Echo time glides, never jumps. No sample-to-sample step above a set threshold during knob sweeps.
* **Safety:** Use denormal protection (`juce::ScopedNoDenormals`) and a DC blocker in feedback.
* **Seed & Transport Recall:** The seed lives in plugin state. The sequence runs freely during playback. It does not restart on transport start or at a loop point, so the plugin adds no repeating pattern. The seed applies when the instance loads and again at the start of an offline render (`isNonRealtime()`), so bounces are repeatable. `[Agreed from open question 4]`
* **Latency:** Reported latency equals the Wander base delay plus the Tremor base delay (32.6 ms, 1565 samples at 48 kHz) so Live compensates. Dan accepted this. Plugin delay compensation aligns clips. Monitoring a live input will hear the 32 ms, so check it in Live during the first host test.
* **Channel Layout:** Stereo only. A mono input is processed as dual mono. `[Agreed]`

---

## 8. Verification Tests & Benchmarks
Agreed. Same structure as Oort: standalone DSP tests in `Tests/dsp`, and a host in `Tests/host` that runs the real processor, with a snapshot mode. Full builds exceed a 300 second command limit, so run them detached and poll.

### Centre-State Measurements (Repeated Every Release)
* Level change at 12 o'clock on a 1 kHz sine at -18 dBFS.
* Bandwidth at -3 dB, second harmonic level, noise floor with a silent input.
* Pitch deviation over a 10 minute render: RMS and peak in cents.

### Per-Module & Host Tests
* **Wander:** Peak and RMS cents at 7, 12 and 5 o'clock. Delay never leaves its cap over a simulated hour. Mean pitch over 10 minutes stays inside the hard bound of 0.17 cent. Spectral check: no peak above 4 times its neighbours, which noise does not produce and a periodic component would.
* **Tremor:** Pitch effect under 1 cent at every setting. Amplitude and stereo ranges match the table.
* **Age:** Frequency response sweeps, harmonic levels, width via mid/side ratio, aliasing level at 2x oversampling.
* **Dust:** Event rate and level statistics against the table. Silence in gives silence out after the 3 s tail, except past 95% of travel on either side, where the gate is fully open.
* **Echo:** First repeat time equals the formula at seven knob positions. Maximum settings with full-scale noise for 60 s give no NaN and no peak above 1.0. Loop gain below 1 at all frequencies.
* **Pace:** Zero mean pitch and zero mean delay change across a sweep. Echo spacing stays within 2% per repeat.
* **Influence Matrix:** All 12 relationships match the table. Source at centre gives zero. Adjacent knob steps of 0.001 never change a strength by more than 0.01 (measured 0.0031). No dependency on another control's strength. `Tests/dsp/influence_test.cpp` has 17 checks: 1 to 5 test the matrix, 6 to 13 the first eight hooks, and 14 to 17 the four Pace hooks. Each hook is checked for bit-for-bit silence at strength 0, for its size and character at +1 and -1, and for its bounds at 1.5. Host check O renders the real plugin and expects all 12 relationships to change the sound with a primary and its source both at 80%.
* **State & MIX:** Identical offline render after save and reload with the same seed. At `MIX 0%`, the output equals the input delayed by the reported latency, within -120 dB. At `50%`, the level of broadband noise stays within 0.7 dB of the equal-power average of the dry and wet levels (measured 0.00 dB). A single sine is not a valid probe: it swings between about -30 dB and +3 dB over two minutes as the two paths drift in and out of phase.
* **Host & Snapshot:** Automate each knob end to end and check for clicks. Snapshot render of the editor.
* **CPU Cost:** CPU per instance at 48 kHz, stereo, 512 sample buffer. Measured on the 28 November build in the Linux test host, with Wander at +100%: 60 s of audio in 0.98 s, 1.64% of one core.

### Final 28 November Build Results
* The Dust, pace and influence tests were rerun after Dan's curve and end with `FAILS: 0`.
* The host test, rebuilt from the final sources, also ends with `FAILS: 0`, including check M (hiss -63.0 dBFS at +100%) and check O (12 of 12 relationships change the sound).
* The travel, organicmod, age, echo, tremor and wander tests do not include `Dust.h` and were last run on the build just before Dan's curve, also at `FAILS: 0`.
* The editor snapshot renders at `680` by `600` with the layout unchanged.
* CPU in the test host: 60 s of audio in 1.01 s, **1.68% of one core**, including the test's own noise generator and buffer copying.

---

## 9. Lessons Carried Over from Oort
* JUCE 8 needs `FontOptions` for fonts. Slider attachments overwrite text functions set on the slider, so set them on the parameter.
* JUCE's dashed-stroke routine joins sub-paths with a stray chord. Draw dotted lines by hand.
* Keep long builds and any test that needs a window or a timer on the message thread.
* Look at a rendered snapshot before saying a layout works.
* Oscillator-style aliasing was an Oort edge case. For Driftloom the equivalent risk is the Age saturator, so oversample it from the start.
* In an effect VST3 in Live, the audio arrives on the main input bus. Check this in the first host test.

---

## 10. Risks & Edge Cases
* **Latency:** A 32 ms delay is audible when monitoring live input. Reducing it shortens the slow Wander movement and removes the Pace lookahead.
* **Slow Wander and short bounce:** The slow drift (time constant about 16 s) is inaudible in a short loop. Preset audition will not show it.
* **Echo glide:** A time glide of 100 to 300 ms makes a pitch slide on every adjustment. This is intended, but automation may sound exaggerated.
* **Dust in the mix:** At either extreme the gate is open and noise reaches about -63 dBFS (hiss) or -60 dBFS RMS (crackle) in silence, which adds up across many instances.
* **Overlap with Caldera and Aetheris:** Age saturation and Echo diffusion are techniques those instruments own. Keep them small and shared via the manifesto's family table.
* **Centre is a processing state:** `MIX` at `0%` is the bypass: the dry signal, delayed by the reported latency, with Echo and Dust muted. 12 o'clock on the six controls is never a bypass.

---

## 11. Open Questions Log
Questions 1 to 10 have Dan's answers or are closed. **Question 11 is the only open item.**

1. **Reported latency of ~32 ms acceptable?** *Recommendation: yes.* Dan asked about Ableton track delay; resolved as agreed (Live PDC compensates automatically).
2. **Should Dust be gated by input activity?** *Recommendation: yes below 4 o'clock.* Dan agreed, asking that turning fully open in either pos or neg opens the gate so it can be a sound source. Built and agreed.
3. **Add a MIX control?** Resolved to a global `MIX` sitting in the bottom utility bar outside the six character controls. Built and agreed.
4. **Restart random sequence on transport start or run freely?** Resolved to free-running during playback, resetting to saved `SEED` on load and offline bounce (`isNonRealtime()`). Agreed.
5. **Is 700 ms the right max for Echo, and is tempo sync excluded?** Tempo sync excluded; 700 ms (864 ms at 100% headroom) kept and signed off. Agreed.
6. **Which candidate hooks in the influence matrix are worth keeping?** Auditioned and signed off. Closed.
7. **Should secondary influence show in the interface?** Subtle, static 1 px ochre hairlines at 22% opacity with endpoint dots built and signed off. Agreed.
8. **Is 9 o'clock meant to be 50% travel or 60% angle?** Resolved to a smooth monotone power-law travel curve (`Travel.h`) rather than anchoring to 9 o'clock. Agreed.
9. **How strong should centre Dust be?** Resolved to Dan's custom curve (`-75 + 12 * (e / 1.25)^1.3`), peaking at -63.0 dBFS at +100%. Signed off.
10. **Are the four Pace hooks the right character and size?** Dan: "very happy with all of them" (28 November). Closed.
11. **[OPEN] Centre Dust hiss step:** The positive Dust hiss now starts at -75 dBFS and the negative side at -72 dBFS, creating a 3 dB step across 12 o'clock when the gate is open. Match the negative side with `s.hissDb = -75.0 - 12.0 * u`, or leave it as is?
---

## 12. Next Steps & Roadmap
1. **Plugin shell, OrganicMod, Wander and MIX:** Built and tested. *(Done)*
2. **OrganicMod.h boundedness and repeatability:** Tested. *(Done)*
3. **Core modules (`Wander`, `Tremor`, `Age`, `Echo`, `Dust`, `Pace`):** Built, tested, and signed off in Live. *(Done)*
4. **Influence matrix (all 12 relationships):** Built, tested, auditioned, and signed off on 28 November. *(Done)*
5. **Editor window:** Built and signed off on 28 November. *(Done)*
6. **Resolve Open Question 11:** Decide whether to smooth the 3 dB Dust hiss step at 12 o'clock.
7. **Centre-state listening validation:** Final cross-material check on drums, piano, and pads.
8. **Release polish (later, as with Oort):** Schematic data sheets, factory presets, a resizable window, and an AU build.
