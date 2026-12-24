# FLUXION
**User Guide**  
*Phreaddee Audio Instruments*

---

### What Fluxion Is
Fluxion is a kinetic delay instrument built around **tethered chaos**. It uses five interconnected delay chains, dynamic rhythmic gating, and two independent capture engines (**Loop** and **Hold**) to send your audio on wild, tangled journeys—while always keeping a recognizable link to the original sound and a clear way back.

Unlike standard multi-tap delays that rely on rigid, predictable patterns or runaway feedback loops, Fluxion behaves like an active electrical circuit. Its repeats branch across frequency bands, swap timing ratios, soften or saturate over time, and wander organically inside the feedback loop while leaving your dry signal untouched.

---

### The Golden Rule: 12 O’Clock Is Home
On most plugins, 12 o'clock means "off." On Fluxion, **12 o’clock is your musical anchor.**

When you first load Fluxion, all nine main controls sit dead centre. This gives you an immediate, clean, playable quarter-note delay at 1000 Hz with balanced feedback—ready to use with zero setup.

* **Two Sides to Every Dial:** Turning any bipolar control to the **left** or **right** does not make the sound "worse" or "better"—it steers Fluxion toward a completely different physical behaviour.
* **The Way Back:** No matter how tangled things get, returning controls to **12 o’clock**—or pulling back **ENERGY** and **MIX**—immediately draws the chaos back toward your source.

---

### The Nine Main Controls

#### Time Group (Top Row)

##### GRID — *Rhythmic pulse*
Sets the core timing of the main delay, the rhythmic Gate, and the Loop/Hold capture lengths.
* **Centre (12 o'clock):** Classic `1/4` note (or `500 ms` when switched to MS mode).
* **Left (Negative):** Stretches time into longer divisions—from dotted `1/4` and `1/2` notes all the way out to `4 bars` (or up to `8 seconds` in MS mode).
* **Right (Positive):** Accelerates into rapid subdivisions—from `1/8` and `1/16` down to razor-sharp `1/64` bursts (or `31.25 ms` in MS mode).
* **SYNC / MS Switch:** Toggles between host tempo lock (`SYNC`) and free-running milliseconds (`MS`).

##### ORBIT — *Tonal centre*
Sets the central frequency focus (`250 Hz` to `4 kHz`, `1000 Hz` at noon) of the main delay engine. When **COMPLEXITY** is engaged, the four surrounding delay chains automatically arrange themselves in octave steps above and below **ORBIT**.

##### COMPLEXITY — *Multi-chain branching & timing inversion*
Controls how many frequency-split delay chains are active and how their speeds relate to each other.
* **Centre (12 o'clock):** Only the single central chain runs, keeping repeats clear and focused.
* **Left (Negative):** Wakes up two secondary octave chains and then two outer tertiary octave chains—with **higher frequencies running slower** and **lower frequencies running faster**.
* **Right (Positive):** Wakes up the same four octave chains, but **inverts the timing**—so **higher frequencies chatter rapidly** while **lower frequencies pulse slowly** underneath.

---

#### Level Group (Middle Row)

##### PRESENCE — *Balance between core and branches*
Shapes the volume relationship between the central delay chain and the outer octave branches. *(Requires **COMPLEXITY** away from centre to hear the outer chains.)*
* **Left (Negative):** Spotlights the central chain (`+3 dB`) while tucking the outer octave chains into the background (`-9 dB`).
* **Centre (12 o'clock):** Balanced blend across all active chains.
* **Right (Positive):** Lifts the secondary and tertiary octave chains forward (`+6 dB`) while pulling the central chain back (`-3 dB`), creating shimmering harmonic cascades.

##### ENERGY — *Feedback, accumulation & sustain*
Governs how much signal feeds back into each delay chain.
* **Left (Negative):** Short, tight reflections (`10%` feedback) that step out of the way immediately.
* **Centre (12 o'clock):** Classic, musical decay (`45%` feedback) with several clear repeats.
* **Right (Positive):** Dense, long-sustaining accumulation (up to `95%` feedback) with darkened damping—built with internal safety limits so it blooms without blowing up.

##### GATE — *Rhythmic movement on the wet signal*
Applies a rhythmic volume pattern strictly to Fluxion’s wet signal—never interrupting your dry track or choking off the internal feedback tails. One full gate cycle equals one **GRID** division.
* **Centre (12 o'clock):** Completely open, with no rhythmic gating.
* **Left (Negative):** Crisp, choppy **square-wave** gating that slices repeats into rhythmic stutters.
* **Right (Positive):** Smooth, **sine-like** swells that make echoes breathe and pulse in time with your track.

---

#### Texture Group (Bottom Row)

##### CHARACTER — *Identity of the repeats*
Changes the stereo and harmonic personality of each echo without acting like a static EQ.
* **Left (Ping-Pong):** Sums the input and bounces repeats cleanly back and forth between the left and right channels.
* **Centre (12 o'clock):** Clean, transparent digital repeats.
* **Right (Analogue):** Engages a warm, oversampled saturator and darkens the feedback loop (`8 kHz` down to `4.5 kHz`), making each repeat soften and thicken like vintage tape.

##### DIFFUSE — *Frequency-dependent softening & spread*
Smears and spreads repeats inside the feedback loop—meaning the first echo stays crisp while each subsequent repeat dissolves further into space.
* **Left (Warm Lows):** Diffuses and slightly boosts the low end (`+2 dB` below `400 Hz`) while leaving high frequencies crisp and defined.
* **Centre (12 o'clock):** Defined, un-smeared repeats.
* **Right (Soft Highs):** Keeps the low end tight while smearing and gently low-passing the highs (down to `2.5 kHz`) into a silky halo.

##### WANDER — *Living movement inside the feedback path*
Adds organic, non-repeating drift strictly inside the feedback paths. Your dry audio never wavers.
* **Left (Timbral Drift):** Slowly shifts the feedback filter and stereo balance over several seconds, giving long tails subtle tonal colouration.
* **Centre (12 o'clock):** Barely-there micro-movement that keeps repeats from sounding static.
* **Right (Timing & Pitch Drift):** Introduces gentle, bounded delay fluctuations (capped at 3 cents per pass) so repeats warble like an aging tape mechanism without ever spiraling out of tune.

---

### Loop & Hold Capture Engines

#### LOOP (Top Right Panel) — *Grid-quantised phrase looper*
Captures up to **4 bars** (or `8 seconds` in MS mode) locked cleanly to your **GRID** boundaries.
* **LOOP Button (5 States):**
  1. **LOOP (Off):** Idle and empty.
  2. **ARMED (Pulsing):** Waiting for the next Grid boundary to start recording.
  3. **REC (Solid):** Actively recording audio. Pressing again schedules the stop at the next Grid boundary. *(Pressing while playing schedules a seamless replacement loop at the next boundary.)*
  4. **STOPPING (Pulsing):** Waiting for the next Grid boundary to finish recording and start playback.
  5. **PLAY (Outline):** Loop playing back continuously.
* **PRE / POST:** Choose whether Loop records your clean input (`PRE`) or the output of the main delay chains (`POST`).
* **CLEAR:** Immediately fades out (`20 ms`) and clears the loop from any state.
* **VOLUME & FEEDBACK:** Independent level (`-∞` to `+6 dB`) and regenerative feedback (`0%` to `100%`), which routes each pass back through **CHARACTER** and **DIFFUSE**.
* **IN MIX / BYPASS:** Choose whether the Loop blends through the global **MIX** knob (`IN MIX`) or stays audible at full level even when **MIX** is turned down to `0%` (`BYPASS`).

#### HOLD (Bottom Right Panel) — *Instant retroactive stutter & freeze*
Because Fluxion constantly listens to a running buffer behind the scenes, pressing **HOLD** freezes the **last Grid division** immediately with zero wait.
* **HOLD Button:** Press to freeze and repeat the last Grid division; press again to release with a smooth `50 ms` fade. *(The captured Grid length stays locked until you release Hold, even if you turn the **GRID** knob while holding.)*
* **SOURCE (`PRE` / `POST` / `LOOP`):** Captures from your dry input, the main delay output, or the active Loop playback.
* **LENGTH (`100%` down to `1 ms`):** Shrinks the repeating playback window smoothly without destroying your captured audio—turning rhythmic bar loops into rapid stutters, pitched buzzes, or granular textures. Sweeping back to `100%` restores the full phrase intact.
* **VOLUME & IN MIX / BYPASS:** Independent output level and Mix-bypass routing so you can perform live freezes even with dry delay mix at `0%`.

---

### Bottom Utility Strip
* **INPUT:** Sets the level entering Fluxion (`-∞` to `+12 dB`) with gentle soft-clipping.
* **IN / OUT Meters:** Shows incoming and outgoing signal levels.
* **MIX:** Equal-power dry/wet blend (`0%` to `100%`, defaulting to `35%`). At `0%` (with Loop/Hold set to `IN MIX`), Fluxion acts as an exact, zero-latency bypass.
* **OUTPUT:** Sets your final volume leaving the plugin (`-∞` to `+12 dB`).

---

### Quick Starting Points

#### Everyday Essentials
* **Classic Quarter-Note Anchor (Default):** Leave all nine knobs at **12 o’clock** (`GRID 1/4`, `ORBIT 1000 Hz`, `ENERGY 0%` centre = `45%` feedback, `MIX 35%`). Clean, immediate musical delay that sits naturally behind vocals, keys, or guitars.
* **Vintage Ping-Pong Tape:** **CHARACTER** `-80%` (left), **DIFFUSE** `+35%`, **WANDER** `+30%`, **ENERGY** `+15%`, **GRID** `1/8d`. Bounces dotted-eighth echoes across the stereo field with softening highs and subtle tape flutter.
* **Analog Dub Send:** **CHARACTER** `+75%`, **DIFFUSE** `-45%`, **ORBIT** `-30%` (`~550 Hz`), **ENERGY** `+65%`, **MIX** `100%` (for a return track). Thick, saturated low-mid repeats that bloom into warm dub clouds without muddying the top end.
* **Emergency Cooldown:** Double-click **COMPLEXITY**, **GATE**, and **WANDER** back to **12 o’clock**, and pull **ENERGY** left (`-40%`) to immediately tame wild multi-chain chaos back to a simple, dry-leaning echo.

#### Rhythmic & Kinetic Cascades
* **Shimmering High-End Flutter:** **COMPLEXITY** `+80%`, **PRESENCE** `+60%`, **ORBIT** `+45%` (`~2 kHz`), **GRID** `1/4`, **DIFFUSE** `+40%`. Splits your signal into five octave chains where high frequencies chatter at `1/16` speed while low-end echoes anchor the half-note pulse.
* **Sub-Bass Pendulum:** **COMPLEXITY** `-75%`, **PRESENCE** `+40%`, **ORBIT** `-40%` (`~450 Hz`), **DIFFUSE** `-50%`. Inverts the timing so low-end repeats bounce rapidly (`1/16`) underneath slow, drifting upper harmonics (`1 bar`).
* **Choppy Stutter Pulse:** **GATE** `-85%`, **GRID** `1/16`, **ENERGY** `+45%`, **CHARACTER** `-60%`, **MIX** `50%`. Slices ping-pong delay tails into razor-sharp sixteenth-note rhythmic patterns locked to your DAW tempo.
* **Breathing Swell Delay:** **GATE** `+80%`, **GRID** `1/2`, **COMPLEXITY** `+50%`, **DIFFUSE** `+65%`, **ENERGY** `+55%`. Uses sine-wave gating to make multi-tap diffused clouds swell in and out on every half note.

#### Synths, Guitars & Vocals
* **Evolving Ambient Halo:** **COMPLEXITY** `+65%`, **DIFFUSE** `+80%`, **WANDER** `-70%`, **ENERGY** `+70%`, **MIX** `45%`. Wraps dry pads or fingerpicked guitar in slowly shifting, low-passed echoes that dissolve into a wide stereo wash.
* **Slapback Vocal Thickener:** **SYNC / MS** set to `MS`, **GRID** `-45%` (`~115 ms`), **ENERGY** `-75%`, **CHARACTER** `+40%`, **MIX** `30%`. A tight, single-repeat saturated slapback that adds depth and warmth to lead vocals without cluttering lyrics.
* **Warped Cassette Echo:** **WANDER** `+75%`, **CHARACTER** `+85%`, **DIFFUSE** `+50%`, **ORBIT** `-20%`, **ENERGY** `+35%`. Pushes pitch drift and analogue saturation to give clean electric pianos or mono synths a fragile, worn-tape character.
* **Stereo Octave Widener:** **COMPLEXITY** `+45%`, **PRESENCE** `+50%`, **CHARACTER** `-90%`, **GRID** `1/16`, **ENERGY** `-60%`, **MIX** `35%`. Uses rapid ping-pong octave taps to turn a narrow mono synth lead into a wide, rhythmic stereo hook.

#### Live Looping & Performance Stutters
* **Hands-Free 2-Bar Guitar/Synth Looper:** Set **GRID** to `2 bars`, **LOOP SOURCE** to `PRE`, and **LOOP MIX** to `BYPASS`. Press **LOOP** to arm on the next bar, play your riff, press **LOOP** again to close the loop, and turn **MIX** to `0%` to play solo over your loop.
* **Degrading Tape Loop:** Capture a phrase with **LOOP**, set **LOOP FEEDBACK** to `65%`, turn **CHARACTER** to `+70%` and **DIFFUSE** to `+55%`. Every time the loop repeats, it passes through saturation and diffusion, slowly melting into ambient texture.
* **Instant Bar-End Glitch Freeze:** While a drum beat or vocal plays, set **GRID** to `1/4` and **HOLD SOURCE** to `POST`. Hit **HOLD** right after a snare or vocal syllable to freeze the beat, then sweep **HOLD LENGTH** down toward `5%` for a pitched granular buzz.
* **Loop-to-Hold Stutter Remixer:** With a phrase playing in the **LOOP** engine, set **HOLD SOURCE** to `LOOP` and **HOLD MIX** to `BYPASS`. Toggle **HOLD** on and off with **HOLD LENGTH** at `25%` to perform rhythmic sixteenth-note stutters directly over your own loop.

---

### Practical Tips
* **Zero Latency Tracking:** Fluxion introduces zero sample delay, making it ideal for playing live guitar, synths, or vocals directly into the **LOOP** and **HOLD** engines.
* **Protect Your Loops Across Saves:** To keep your DAW project files lightweight and prevent unexpected audio from blasting when you open a session, Fluxion saves all your knob settings and random seed—but always starts with **LOOP** and **HOLD** cleared and idle.
* **Unique Motion per Track:** Every new instance of Fluxion initializes with its own internal seed, ensuring that two instances on different tracks never drift or wander in artificial lockstep.
