# CALDERA
**User Guide**  
*Phreaddee Audio Instruments*

---

### What Caldera Is
Caldera is a nonlinear sound-shaping instrument designed around **controlled power**. At ordinary settings, it acts like a rich, warm, tasteful tape saturator. When pushed deliberately, it roars—sculpting weight, dynamics, harmonics, and digital grit into something physical and alive.

Unlike traditional distortion or compression plugins where turning a knob simply adds "more" of one effect, Caldera places four expressive forces in a triangle. Turning any control to the **left** or **right** steers the instrument toward a completely different physical behaviour. Neither side is "safer" or "more extreme"—each has its own character, and any eruption feels earned rather than random.

---

### The Golden Rule: 12 O’Clock Is Simmer
On most plugins, 12 o'clock means "off." On Caldera, **12 o’clock is Simmer.**

When you first load the plugin, all four triangle controls sit dead centre. This is Caldera’s resting state—a hot, rounded, musical tape-style saturation with gentle glue that adds warmth and body right out of the box.

* **Predictable at Home:** At Simmer, Caldera is completely steady and repeatable. Unpredictability and instability only wake up as you push the controls away from centre.
* **The Way Back:** No matter how fierce things get, returning **VENT** to 12 o'clock immediately pulls the machine back from boiling over.

---

### The Triangle Controls

#### HEAT (Top) — *Harmonic character*
Decides how harmonic energy behaves—whether it fractures apart or builds into a dense glow.
* **Left (Fracture):** Rough, grainy, and unstable. Splits the sound into bands whose drive and character wander organically, creating brittle, unpredictable textures that stay mono-coherent without sounding like static noise.
* **Centre (Simmer):** Rounded, warm, even-handed saturation.
* **Right (Combustion):** Blooming, dense, and incandescent. Stacks rich, coherent harmonics onto the signal for thick, glowing saturation that stays musical even when driven hard.

#### MASS (Bottom Left) — *Weight and substance*
Shapes how heavy or hollowed-out the sound feels. It is not a simple bass boost or EQ—it dynamically reshapes the low end and body in response to your playing.
* **Left (Erosion):** Hollowed, exposed, and raw. Loud hits cause the low end to dip and give way while the upper frequencies step forward with crisp, shifting edges.
* **Centre (Simmer):** Natural, balanced body.
* **Right (Compaction):** Dense, heavy, and focused. Concentrates low-end weight with rich harmonics, tightens the low-mid punch, and pulls the sub-bass toward a solid, centered mono core.

#### PRESSURE (Bottom Right) — *Response to force*
Governs compression, clipping, and how transients behave when pushed against a ceiling.
* **Left (Implosion):** Constrained, pinched, and inward-crushing. Clamps down instantly on loud hits, pulling quiet room tails forward and folding peaks back in on themselves.
* **Centre (Simmer):** Soft, invisible glue with gentle peak rounding.
* **Right (Rupture):** Forceful, explosive, and sharp. Lets initial drum and note attacks punch through before slamming into an asymmetric hard clip.

#### VENT (Centre) — *How fiercely the forces interact*
Sitting in the middle of the triangle, **VENT** is neither a volume knob nor a stereo pan—it is the pressure valve that lets the cauldron boil over.
* **Centre (12 o'clock):** Keeps the cauldron at a controlled simmer. Heat, Mass, and Pressure still shape your sound, and subtly influence each other, but the digital destruction layer stays completely silent.
* **Left (Negative):** Favours the darker, more unstable interactions between the outer controls (Fracture, Erosion, Implosion) and feeds raw, pre-Heat audio into the parallel digital grit layer.
* **Right (Positive):** Favours the heavier, denser interactions (Combustion, Compaction, Rupture) and feeds already-saturated audio into the parallel grit layer.
* **Full Eruption:** Moving **VENT** away from centre wakes up a parallel digital bit-reduction layer that adapts its texture to whichever way you have steered Heat, Mass, and Pressure. Pushing **VENT** alone adds a touch of crisp edge, while reaching full, 2-bit destruction requires pushing all four controls away from 12 o'clock.

---

### Hidden Connections
You may notice faint ember lines tracing the edges of the triangle and linking each outer corner to **VENT**. Beneath the surface, turning any primary control quietly alters how the other two behave—for example, heavy low-end Mass can make Pressure pump harder, while unstable Heat can make Pressure’s clipping wander.

You never need to route or manage these relationships—just steer the four controls by ear, and Caldera will weave the forces together automatically.

---

### Bottom Utility Strip
* **INPUT:** Sets the level entering the instrument (`-∞` to `+24 dB`). Pushing **INPUT** hotter drives Caldera’s initial soft-clipper and pushes the entire triangle harder.
* **IN / OUT Meters:** Shows incoming and outgoing levels. Aim for the orange and Molten Ember bars for healthy saturation; dark red warns when peaks are hitting the upper ceiling.
* **MIX:** Blends your dry signal with Caldera’s processed sound (`0%` to `100%`). At **0%**, Caldera acts as a pure, zero-latency bypass.
* **OUTPUT:** Sets your final volume leaving the plugin (`-∞` to `+12 dB`). *(Note: Caldera automatically compensates for internal gain changes as you turn the triangle knobs, and gently lowers its output ceiling as Vent opens to protect your speakers.)*

---

### Quick Starting Points

#### Everyday Essentials
* **Hot Tape Channel (Default):** Leave all four triangle controls at **12 o’clock** and nudge **INPUT** (`+2` to `+4 dB`) to taste. Instant analog warmth and subtle peak control for vocals, synths, or buses.
* **Bubbling Cauldron:** Leave **HEAT**, **MASS**, and **PRESSURE** at **12 o’clock**, and turn **VENT** right (`+65%`). Introduces a subtle layer of digital grit underneath clean saturation without tearing the track apart.
* **Controlled Roar:** **HEAT** `+75%`, **MASS** `+70%`, **PRESSURE** `+75%`, **VENT** `+80%`. Pushes all four forces together into dense, incandescent saturation, centered sub-weight, and crunchy 4-bit parallel edge.
* **Emergency Cooldown:** Whenever a sound gets too wild, double-click **VENT** back to **12 o’clock** to immediately shut off the digital destruction layer while keeping your analog tone intact.

#### Bass & Low End
* **Monolithic Sub Anchor:** **MASS** `+70%`, **HEAT** `+30%`, **PRESSURE** `-25%`, **VENT** `0%`. Concentrates sub-bass into a tight mono core with warm upper harmonics so basslines cut through on small speakers.
* **Torn Synth Bass:** **MASS** `+60%`, **PRESSURE** `+65%`, **HEAT** `+45%`, **VENT** `+50%`. Uses Rupture and Compaction together to tear open the low end with aggressive, asymmetric clipping.
* **Hollowed Post-Punk Bass:** **MASS** `-55%`, **HEAT** `-35%`, **PRESSURE** `+40%`, **VENT** `-40%`. Scoops out muddy low-mids dynamically on loud notes while exposing gritty, pick-attack bite.

#### Drums & Percussion
* **Punchy Room Smash:** **PRESSURE** `-75%`, **HEAT** `+35%`, **MASS** `+20%`, **VENT** `-30%`, **MIX** `55%`. Uses Implosion to crush drum rooms and pull cymbal tails up, blended back in parallel for massive energy.
* **Transient Snap & Grit:** **PRESSURE** `+70%`, **MASS** `-30%`, **HEAT** `+25%`, **VENT** `+35%`, **MIX** `70%`. Lets kicks and snares crack through cleanly before clipping the peaks into sharp, energetic saturation.
* **Broken Tape Drum Machine:** **HEAT** `-65%`, **MASS** `-40%`, **PRESSURE** `-50%`, **VENT** `-70%`. Unstable, grainy harmonics paired with pinched dynamics and raw pre-Heat digital crunch.

#### Synths, Keys & Guitars
* **Incandescent Lead Synth:** **HEAT** `+80%`, **MASS** `+25%`, **PRESSURE** `+30%`, **VENT** `+40%`. Stacks dense, glowing harmonics onto mono synths or leads so they bloom in a mix without needing extra EQ.
* **Brittle Glass Keys:** **HEAT** `-60%`, **MASS** `-65%`, **PRESSURE** `-20%`, **VENT** `-55%`. Thins out heavy low-mids and adds shifting, fragile top-end shimmer to electric pianos or pads.
* **Scorched Fuzz Guitar:** **HEAT** `+75%`, **PRESSURE** `-65%`, **MASS** `+50%`, **VENT** `+65%`, **INPUT** `+6.0 dB`. Combines Implosion's endless sustain with Combustion's harmonic bloom and thick low-end mass.

#### Vocals & Mix Bus
* **Forward Vocal Bite:** **HEAT** `+30%`, **PRESSURE** `-35%`, **MASS** `-15%`, **VENT** `0%`, **MIX** `60%`. Keeps lead vocals pinned right at the front of a dense mix with warm harmonic presence and zero digital harshness.
* **Lo-Fi Megaphone Break:** **MASS** `-80%`, **HEAT** `-50%`, **PRESSURE** `-60%`, **VENT** `-75%`. Strips away sub-weight, folds the midrange inward, and adds rough, broken-speaker texture for intros or drops.
* **Subtle Master Bus Glue:** **HEAT** `+12%`, **MASS** `+10%`, **PRESSURE** `+10%`, **VENT** `0%`, **MIX** `40%`. A gentle touch of Simmer warmth, low-end focus, and transparent transient rounding across a full mix.

---

### Practical Tips
* **Zero Latency for Tracking:** Caldera introduces zero sample delay, making it ideal for playing bass, guitar, or hardware synths live through your DAW without sluggish monitoring.
* **Explore the Outer Rim:** The first 80% of each knob’s turn covers Caldera’s core musical range, while the final 20% unlocks extra headroom where the forces push past their normal limits.
* **Unique Character per Track:** Every instance of Caldera initializes with its own internal seed, ensuring that unstable settings on two different tracks never move in artificial lockstep.
