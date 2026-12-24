# OORT
**User Guide**
*Phreaddee Audio Instruments*

---

### What Oort Is
Oort is a deep-space synthesiser and experimental sound processor inspired by the raw, unpredictable spirit of modular Eurorack systems. Built as an evolving sound engine rather than a traditional synth or standard effect, Oort excels at microtonal shifts, haunted harmonic drones, phase-warped echoes, and happy accidents.

It works both as a **standalone MIDI synthesiser** (generating rich multi-oscillator textures, wavetable scans, and chord clusters) and as a **live audio processor**—letting you feed drums, vocals, guitars, or synth lines from other tracks straight through its filters, resonators, and frequency-shifted delay networks.

---

### How Oort Fits Into Your DAW
Unlike the other four instruments in the Phreaddee suite, **Oort is a MIDI instrument plugin**:

*   **Load It on a MIDI Track:** Place Oort on a standard MIDI track in Ableton Live to play it with a keyboard, MIDI clips, or let it drone continuously on its own.
*   **Processing External Audio:** To run audio from another track through Oort, route that track’s output to Oort’s MIDI track using Ableton’s **Audio From** selector (and set Monitor to **In** or **Auto**), or use the track's sidechain/input routing.
*   **Out-of-the-Box Drone vs. Played Notes:** By default, Oort’s envelope (**ADSR**) is turned **off** so its oscillators drone steadily as soon as you raise **GEN**—letting you sculpt evolving textures hands-free. Turn **ADSR** on whenever you want Oort to respond to MIDI note gates and envelopes.

---

### The Architecture: 9 Engines, 2 Spaces
At the top of the panel, the **A (1–3)** and **B (1–3)** selectors choose between **nine distinct synthesis and processing engines**. Each combination pairs a unique multi-oscillator generator with one of two signature delay/reverb processors—**Metallic Delay** (resonant, cold, and structural) or **Diffuse Delay** (smeared, atmospheric, and liquid)—both featuring a **frequency shifter** inside their feedback loop.

| **Engine** | **Oscillator Generator** | **Space Processor** | **Character** |
|---|---|---|---|
| **1, 1** | Dual Analogue Oscillators | Metallic Delay | Classic cross-mod, ring mod, and crisp resonant echoes |
| **1, 2** | Dynamic Waveshaping Pair | Diffuse Delay | Phase-modulated 16-harmonic shapes feeding a smeared space |
| **1, 3** | 6-Voice Sine Cluster | Metallic Delay | Rich harmonic stacks, phase feedback, and metallic reflections |
| **2, 1** | 4-Voice Wavetable + Bit-Crush | Metallic Delay | Morphing wavetables with continuous bit-depth reduction |
| **2, 2** | 4-Voice Wavetable + Phase Mod | Metallic Delay | Self-modulating wavetable voices with chorus and resonant filter |
| **2, 3** | 4-Voice Wavetable + Wavefold | Diffuse Delay | Folded wavetable harmonics driving audio-rate delay modulation |
| **3, 1** | 4-Voice Scale-Locked Cluster | Diffuse Delay | Chord and interval scans snapped to a major scale with warm drive |
| **3, 2** | 4-Voice Free Cluster Scan | Metallic Delay | Smooth, unquantised microtonal chord glides and metallic echoes |
| **3, 3** | 4-Voice Free Cluster Scan | Diffuse Delay | Microtonal chord morphing dissolving into lush, diffused tails |

*(Tip: Regardless of which engine is active, **GEN WAVE** lets you switch the generator source at any time between **Algo** [the selected engine], **Sine**, **Square**, **Saw**, or **Noise**—all crossfaded smoothly without clicks.)*

---

### The Sound Shaping Grid (Right Panel)
#### MODULATE — *Cross-modulation and internal grit*
Neutral at **12 o’clock**. Turning left or right introduces two completely different kinds of synthesis or distortion depending on the active engine:

*   **Left (Negative):** Engages phase modulation, oscillator feedback, or—in Engine `2,1`—continuous bit-depth reduction down to crunchy 2-bit grit.
*   **Right (Positive):** Engages exponential cross-modulation or ring modulation, bending oscillator pitches into complex, metallic overtones.

#### SPREAD — *Width, detuning, and harmonic fan*
Neutral at **12 o’clock** (where multi-oscillator engines sit in a thick, slowly beating unison).

*   **Left (Negative):** Pulls intervals tighter together or shifts tuning offsets downward—great for dense, focused harmonic clusters.
*   **Right (Positive):** Fans pitches outward across octaves and intervals while spreading the individual voices wide across the stereo field.

#### MIX — *Dry/wet perspective*
Balances your post-VCA signal (`0%` left) against the Metallic or Diffuse Delay processor (`100%` right). At **12 o’clock (`50%`)**, both sit in equal balance.

#### FEEDBACK — *Regeneration and moving notches*
Neutral at **12 o’clock** (single clean repeat, zero regeneration).

*   **Left (Negative):** Feeds the frequency-shifted signal directly back into the delay loop—causing each repeat to spiral continuously upward or downward in pitch.
*   **Right (Positive):** Blends the frequency-shifted signal with the raw delay output, creating sweeping, comb-filtered phase notches that move through the tail.

#### TEXTURE — *Engine-specific character*
Neutral at **12 o’clock**. Its role adapts to suit the chosen **A/B** engine:

*   **Left (Negative):** Typically introduces lush stereo chorus, audio-rate delay modulation, or (in `2,1`) a parallel root sine with a band-pass filter morph.
*   **Right (Positive):** Adds filter resonance, post-VCA saturation drive, oscillator noise modulation, or (in `2,3`) individual oscillator wavefolding.

#### SKEW — *Frequency shift*
Neutral at **12 o’clock** (`0 Hz` shift). Unlike a pitch shifter that preserves musical intervals, **SKEW** shifts every frequency up or down by a fixed number of Hertz (`-1000 Hz` to `+1000 Hz`), turning harmonic chords into bell-like, inharmonic, or alien textures—especially when paired with **FEEDBACK**.

#### SEED — *Structural variation*
Steps through **40 repeatable internal variations** (`0` is neutral). Turning **SEED** re-spaces the internal delay taps and introduces controlled microtonal pitch and wavetable offsets across the oscillators—an instant way to discover unexpected rhythms and tunings.

#### MUTATE — *Timbre and waveform variation*
Scans through **24–25 internal harmonic tables and modulation shapes** (`0` is the clean factory baseline), changing the underlying character of the oscillators without altering your knob layout.

---

### The Core Controls & Modulation Bus (Left Panel)
#### Primary Tone & Space Knobs
*   **TIMBRE:** Scans smoothly through the active engine’s oscillator waveforms, harmonic shapes, or chord cluster positions.
*   **TUNE:** Transposes all oscillators across `-24` to `+24` semitones (`12 o’clock` is concert pitch).
*   **SHADE:** Bipolar tone filter—neutral and bypassed at **12 o’clock**, closing a warm low-pass filter to the **left**, and sweeping a crisp high-pass filter to the **right**.
*   **TIME:** Sets the core delay length from tight `4–5 ms` metallic resonators (`7 o’clock`) through `64–80 ms` (`12 o’clock`) out to `1.0–1.3 second` expanses (`5 o’clock`).
*   **DIFFUSE:** Morphs the processor from distinct, rhythmic echoes (`0%`) into a dense, modulated reverb wash (`100%`).

#### The CV & Drift Matrix
Next to **TIMBRE, TUNE, SHADE, TIME, and DIFFUSE** sit five small blue **attenuverter knobs** (neutral at 12 o’clock). Turning a blue knob right applies positive modulation; turning it left inverts the modulation.

*   **VCA Source (`Open / MIDI / Audio`):** Controls both the main output gate and the control signal sent down the blue CV bus:
    *   **Open:** Keeps the signal open continuously and sends a steady fine-tune voltage to the blue attenuverters.
    *   **MIDI:** Opens the VCA when notes are played and sends a crisp gate envelope to the blue knobs.
    *   **Audio:** Tracks the volume of incoming external audio—turning your drum beat or vocal into an envelope follower that dynamically sweeps **TIMBRE, SHADE, TIME, or DIFFUSE**.
*   **SPEED & DRIFT:** Five independent, slow-moving LFO pairs continuously wander behind the scenes. Raise **DRIFT** to let those organic waves gently animate any parameter whose blue attenuverter is turned away from noon.

#### Generator, Envelope & Utility Bar
*   **GEN & GEN WAVE:** Sets the oscillator volume (`0` is silent when processing external audio only) and chooses between **Algo**, **Sine**, **Square**, **Saw**, or **Noise**.
*   **SUB & ADSR:** **SUB** adds a clean sine wave one octave below the root; **ADSR** activates the four-stage envelope (`A, D, S, R`) to shape notes when playing via MIDI.
*   **INPUT / Meters / OUTPUT:** Gain-stages incoming audio (with gentle soft-clipping up to `+30 dB`) and final output level (`+12 dB`).

---

### Quick Starting Points
#### Drones & Ambient Synthesis
*   **Oort Cloud Horizon:** Engine **3, 3**, **GEN** `75%`, **SUB** `On`, **TIMBRE** `45%`, **SPREAD** `+60%`, **DIFFUSE** `75%`, **FEEDBACK** `+45%`, **SKEW** `+12%`. Slowly morphing microtonal clusters dissolving into a shimmering, frequency-shifted wash.
*   **Diatonic Glass Choir:** Engine **3, 1**, **GEN** `70%`, **SPREAD** `+70%`, **TIMBRE** `35%`, **TEXTURE** `-45%`, **DIFFUSE** `65%`, **DRIFT** `40%` *(nudge **TIMBRE** blue CV right)*. Scale-quantised chord intervals gliding smoothly with lush stereo chorus.
*   **Subterranean Engine Room:** Engine **1, 3**, **GEN** `80%`, **SUB** `On`, **TUNE** `-12 st`, **MODULATE** `-40%`, **SHADE** `-35%`, **DIFFUSE** `50%`, **FEEDBACK** `-35%`, **SKEW** `-8%`. Six phase-locked sines rumbling through a dark, downward-spiralling metallic delay.
*   **Living Wavetable Organism:** Engine **2, 2**, **GEN** `75%`, **MUTATE** `40%`, **MODULATE** `-35%`, **TEXTURE** `+45%`, **DRIFT** `55%` *(nudge **TIMBRE** and **SHADE** blue CVs)*. Self-evolving wavetable harmonics animated by multi-rate LFO drift.

#### Melodic & Playable Synth Patches
*   **Microtonal Pluck Synth:** Engine **1, 1**, **ADSR** `On` (`A: 5 ms, D: 320 ms, S: 20%, R: 450 ms`), **GEN** `80%`, **MODULATE** `+25%`, **SPREAD** `+30%`, **TIME** `55%`, **DIFFUSE** `40%`, **FEEDBACK** `+30%`. Bell-like ring-modulated plucks with crisp metallic echoes.
*   **Folded Lead Brass:** Engine **2, 3**, **ADSR** `On` (`A: 45 ms, D: 400 ms, S: 75%, R: 300 ms`), **GEN** `75%`, **TEXTURE** `+65%`, **SHADE** `-25%`, **DIFFUSE** `45%`. Rich wavefolded wavetables softened by a warm low-pass filter and diffuse tail.
*   **Scale-Snapped Arpeggio Pad:** Engine **3, 1**, **ADSR** `On`, **GEN** `70%`, **SPREAD** `+85%`, **TEXTURE** `+40%`, **TIME** `48%`, **DIFFUSE** `55%`. Plays harmonised major-scale chords from single MIDI notes with warm post-VCA saturation.
*   **8-Bit Cosmic Keys:** Engine **2, 1**, **ADSR** `On`, **GEN** `75%`, **MODULATE** `-55%`, **TEXTURE** `-50%`, **SPREAD** `+40%`, **DIFFUSE** `35%`. Crunches wavetables down to gritty digital bit-depths while blending in a clean root sine underneath.

#### Processing External Audio
*   **Haunted Vocal Shifter:** Mute **GEN** (`0%`), route vocal audio in, select Engine **1, 2**, **MIX** `50%`, **TIME** `60%`, **DIFFUSE** `65%`, **FEEDBACK** `-50%`, **SKEW** `+18%`. Wraps vocals in eerie, upward-drifting diffuse echoes.
*   **Metallic Drum Resonator:** Mute **GEN** (`0%`), route a drum loop in, select Engine **1, 1**, **TIME** `18%`, **DIFFUSE** `30%`, **FEEDBACK** `+55%`, **SKEW** `-15%`, **MIX** `45%`. Turns short delay taps into a tuned, clanging industrial resonator.
*   **Envelope-Controlled Dub Wash:** Mute **GEN** (`0%`), set **VCA** to **Audio**, select Engine **3, 3**, **TIME** `68%`, **DIFFUSE** `50%`, **FEEDBACK** `+50%`, and turn the blue **SHADE** and **DIFFUSE** attenuverters clockwise. Loud snare or synth hits automatically open the filter and bloom the reverb tail.
*   **Audio-Rate Ghost Granulator:** Mute **GEN** (`0%`), route guitar or synth audio in, select Engine **2, 3**, **GEN** `45%` *(with **GEN WAVE** on **Algo**)*, **TEXTURE** `-70%`, **MIX** `65%`, **DIFFUSE** `60%`. Uses the internal oscillators to modulate the delay line at audio rate, shattering incoming audio into shimmering mist.

#### Experimental & Happy Accidents
*   **Instant Anomaly Generator:** Load any engine, turn **SEED** to a random position (`15%–85%`), raise **MUTATE** to `50%`, and nudge **SKEW** just off 12 o’clock (`+6%` or `-6%`). Instantly re-tunes oscillator offsets, delay tap spacing, and feedback pitch drift.
*   **Infinite Notch Barberpole:** Any engine, **DIFFUSE** `80%`, **FEEDBACK** `+75%`, **SKEW** `+5%`, **TIME** `45%`. Creates slowly rising, hypnotic phaser-like notches inside a dense reverb tail.
*   **Self-Oscillating Acid Filter:** Engine **1, 1**, **GEN WAVE** `Noise`, **GEN** `55%`, **SHADE** `-40%`, **TEXTURE** `+85%`, **DRIFT** `60%` *(turn blue **SHADE** CV right)*. Pushes filter resonance into liquid, wandering sweeps over a bed of filtered noise.
*   **Panic Reset / Clean Slate:** Double-click **FEEDBACK**, **SKEW**, **MODULATE**, and **SPREAD** back to **12 o’clock**, and set **SEED** and **MUTATE** to `0%` to return any engine to its pure, grounded baseline.

---

### Practical Tips
*   **Watch the `50%` MIX Sweet Spot:** When processing steady, sustained tones at default `TIME` (`80 ms`) and `50%` `MIX`, a few specific notes can experience natural phase cancellation with the first echo. Nudging `MIX` slightly off centre (`35%` or `65%`), raising `DIFFUSE`, or adding a touch of `DRIFT` keeps every note full and rich.
*   **Save Custom MIDI Mappings:** Every front-panel selector button (**A 1–3**, **B 1–3**, **VCA**, and **GEN WAVE**) exposes its own momentary trigger parameter in Ableton Live so you can map engine switches directly to a MIDI controller or computer keyboard.
