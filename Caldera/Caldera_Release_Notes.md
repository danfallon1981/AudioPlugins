# Caldera Release Notes
**Phreaddee Audio Instruments**  
*Signed-Off DSP Architecture, Control Specifications & Influence Matrix (6 December 2026)*

---

## 1. Signal Flow & Core Architecture

Caldera operates as a **zero-latency** (`0 samples` reported) stereo effect processor. Rather than acting as three isolated effects in series, the signal carrier is governed by twelve cross-coupling influence hooks and a parallel, Vent-gated bit-reduction branch.

```text
Input ──► [1. Input Trim + Soft Clip] ──┬───────────────────────────────────────────────┐ (Dry Tap)
                                        ▼                                               │
                               [2. MASS (3-Band LR4)]                                   │
                                        ▼                                               │
                           [3. PRESSURE (Comp + Clip/Fold, 4x)]                         │
                                        ├──► (Vent Left Tap) ──┐                        │
                                        ▼                      ▼                        │
                           [4. HEAT (Shaper / Bank / 3-Band, 4x)] ──► [Crossfade Tap]   │
                                        │                                  │            │
                                        ▼                                  ▼            │
                               [5. 5 Hz DC Blocker]             [6. REDUX (Base Rate)]  │
                                        │                                  │            │
                                        └──────────► (+) ◄─────────────────┘            │
                                                      │ (Correlation-Matched Sum)       │
                                                      ▼                                 │
                                             [7. Linear MIX] ◄──────────────────────────┘
                                                      │
                                                      ▼
                                        [8. Output Trim + Soft Clip] ──► Output
                                          (Ceiling: 0 dBFS to -3 dBFS)
```

### Global Processing Laws
- **Input & Output Soft Clipping:** Linear up to `0.7`, transitioning smoothly into `tanh` saturation.
- **Speaker-Safe Output Ceiling:** As the destruction gate `G` opens from `0` to `1`, the output soft-clip ceiling scales downward from `0 dBFS` to `-3 dBFS` (weighted by `MIX`), capping worst-case full-scale noise peaks at `<= 0.7080`.
- **Linear `MIX` Law:** Because Caldera's wet path is phase-coherent with the dry tap, `MIX` uses a linear crossfade (`dry * (1 - mix) + wet * mix`), matching the dry signal to `-240 dB` at `0%` without a mid-travel volume bump.
- **Strict Silence & Determinism:** No module injects dither or un-gated noise; digital silence in produces exact `0.0` out at every knob corner.

---

## 2. Parameters & Knob Travel Curve

All four triangle knobs (`HEAT`, `MASS`, `PRESSURE`, `VENT`) store normalised panel values `0.0` to `1.0` (`0.5` = 12 o'clock), displayed as `-100%` to `+100%` across a `288°` sweep.

| Parameter | Range | Default | Notes |
| :--- | :--- | :--- | :--- |
| **HEAT** | `-100%` to `+100%` | `0%` (Simmer) | Top triangle node; Fracture (left) vs. Combustion (right) |
| **MASS** | `-100%` to `+100%` | `0%` (Simmer) | Bottom-left node; Erosion (left) vs. Compaction (right) |
| **PRESSURE** | `-100%` to `+100%` | `0%` (Simmer) | Bottom-right node; Implosion (left) vs. Rupture (right) |
| **VENT** | `-100%` to `+100%` | `0%` (Simmer) | Centre node; scales influences and opens parallel Redux |
| **INPUT** | `-inf` to `+24.0 dB` | `0.0 dB` | Pre-tap input drive into soft clipper |
| **OUTPUT** | `-inf` to `+12.0 dB` | `0.0 dB` | Post-mix output trim |
| **MIX** | `0%` to `100%` | `100%` | Linear dry/wet blend (`0%` = pure dry) |
| **SEED** | Integer (state) | Random per instance | Free-running during playback; resets on offline bounce |

### Nonlinear Travel Curve (`Travel.h`)
With `p = 2 * knob - 1` (`-1` to `+1`), absolute travel `|p|` maps to effect strength `e(|p|)` with **30% extra headroom** above the 80% design point:

| Knob Travel (`|p|`) | Clock Position | Effect Strength `e` | Zone |
| :--- | :--- | :--- | :--- |
| `0%` | 12 o'clock | `0.000` | Simmer resting state |
| `20%` | ~11 / 1 o'clock | `0.275` | Subtle colouration |
| `40%` | ~10 / 2 o'clock | `0.550` | Moderate shaping |
| `60%` | ~9 / 3 o'clock | `0.800` | Strong character |
| `80%` | 7 / 5 o'clock | `1.000` | Full calibrated design target |
| `100%` | Full stop | `1.300` | Over-driven headroom ("roar" zone) |

### 3D Automatic Makeup Table (`Makeup.h`)
A pre-computed `4,851`-point trilinear lookup table (`11` Mass steps × `21` Heat steps × `21` Pressure steps, spanning `-7.9 dB` to `+16.1 dB`) keeps perceived loudness consistent across the triangle without fighting the dynamics stages. At Simmer (12 o'clock), fixed makeup is **`+2.1 dB`**, holding `-18 dBFS` RMS pink noise within `0.03 dB` of unity.

---

## 3. Simmer: The Centre State (`12 O'Clock`)

With all four controls centred, `Mass` and `Redux` are bypassed bit-for-bit, while `Pressure` and `Heat` run at 4x oversampling:
- **Pressure Stage:** Linked stereo RMS compressor (`-10 dBFS` threshold, `1.5:1` ratio, `12 dB` soft knee, `10 ms` attack, `120 ms` release). Averages `0.67 dB` gain reduction (`1.17 dB` max) on `-18 dBFS` pink noise.
- **Heat Stage:** Asymmetric waveshaper `tanh(drive * (x + asym * x^2)) / drive` with `drive = 3.06` and `asym = 0.355`.
- **Measured Harmonic Profile (`1 kHz` at `-18 dBFS`):** **`2.00%` 2nd harmonic** and **`1.20%` 3rd harmonic**, reducing `-6 dBFS` peaks by `4.2 dB`.

---

## 4. Primary Control Specifications

### HEAT (Top) — Harmonic Structure
*Measured at `80%` turn (`e = 1.0`) on a `220 Hz` sine at `-12 dBFS`:*

| State | DSP Implementation | Measured Signature |
| :--- | :--- | :--- |
| **Fracture** (`Left`) | Phase-compensated 3-band split (`300 Hz`, `3 kHz`). Band drives `4`, `14`, and `40`, each wandering up to `10x` either way on seeded bounded walks (`6`, `25`, `80 Hz` corners). Band asymmetry (`0.20` base) wanders `±0.25`, updating every `32` samples with smooth crossfades, followed by a 2-stage allpass phase spread near `1.2 kHz`. | Incoherent, odd-dominant rough texture: **`-14.3 dB`** even-to-odd harmonic ratio, **`4.78 dB`** crest factor, `260%` 2nd-harmonic variance across `100 ms` slices. |
| **Combustion** (`Right`) | `4x`-oversampled shaper at `drive = 11.0`, `asym = 0.30` with a `+9.5 dB` pre-lift above `2.5 kHz`. Feeds a deterministic Chebyshev harmonic bank (orders `2` through `7`, weighted `1 / (k/2)^2`, level `0.50`) driven by the shaper's saturated output. | Coherent, even-dominant incandescent glow: **`+12.2 dB`** even-to-odd ratio, **`3.56 dB`** crest factor, **`19` harmonics** above `-60 dB` (`25` at `100%` turn). |

### MASS (Bottom Left) — Weight & Substance
*Phase-compensated 4th-order Linkwitz-Riley crossover at `150 Hz` and `600 Hz` (skipped bit-for-bit at 12 o'clock):*

| State | DSP Implementation | Measured Signature |
| :--- | :--- | :--- |
| **Erosion** (`Left`) | Dynamic low-band ducking up to **`-24 dB`** on loud hits; `50%` blend of a 2nd-order allpass at `300 Hz` to hollow low-mids; `+5 dB` first-order shelf above `4 kHz` into a top-band saturator (`drive = 2.5`); crossover corners wander up to `30%` on bounded walks (`0.05–0.5 Hz`). | Dynamic low-end collapse: an `80 Hz` tone drops `-0.10 dB` at `-30 dBFS`, `-9.9 dB` at `-18 dBFS`, and **`-18.6 dB`** at `-6 dBFS`, with a `-14.9 dB` hollow at `300 Hz` and `+3.7 dB` lift at `10 kHz`. |
| **Compaction** (`Right`) | Low band (`< 150 Hz`) boosted `+12 dB` into an asymmetric saturator (`drive = 10.0`, `asym = 0.20`) and narrowed toward mono (`side gain = 0.20` at `80%`, `0.00` at `100%`). Low-mid band (`150–600 Hz`) saturated (`drive = 3.0`), boosted `+4 dB`, and compressed `3:1` (`30 ms` attack, `250 ms` release). | Dense low-end authority: `+11.75 dB` at `60 Hz`, `-14.7 dB` 3rd harmonic on `80 Hz` at `-12 dBFS`, `5.2 dB` average low-mid compression, and `0.21` stereo side/mid ratio at `60 Hz`. |

### PRESSURE (Bottom Right) — Response to Force
*Stereo-linked RMS detector (`0 ms` lookahead) into `4x`-oversampled clip/fold stage:*

| State | DSP Implementation | Measured Signature |
| :--- | :--- | :--- |
| **Implosion** (`Left`) | Threshold drops from `-10` to **`-36 dBFS`**, ratio rises from `1.5:1` to **`12:1`**, attack tightens from `10 ms` to **`0.5 ms`**, release shortens to `40 ms`. Restores `+23.9 dB` pre-shaper makeup at `-9.2 dBFS` reference into a wavefolder (engaging above `40%` turn, fold threshold dropping to `0.25` at `80%` and `0.10` at `100%`). | Pinched, inward-folding dynamics: `27.5 dB` gain reduction at `-6 dBFS`, lifting quiet tails forward and folding `~2.6%` of samples at `80%` (`~30%` at `100%`). |
| **Rupture** (`Right`) | Pre-drive rises up to **`+18 dB`**, compressor ratio relaxes to `1.1:1`, and attack lengthens to **`30 ms`** so transients pass unimpeded (`+3.00 dB` burst overshoot) into an asymmetric hard clipper (`+0.75` / `-0.60` full-scale ceilings). | Explosive transient punch: `17.53 dB` small-signal drive gain, `+3.00 dB` transient attack snap, and asymmetric hard clipping. |

---

## 5. Vent & Parallel Redux (`Redux.h`)

**VENT** governs the destruction gate `G`, moves the Redux tap point, and weights the 12-hook influence matrix:

1. **Destruction Gate (`G`):**
   $$G = \min\Big(1.5,\; e(	ext{Vent})^2 	imes (0.7 + 0.3 \cdot c)\Big)$$
   where $c = rac{1}{3}ig(e(	ext{Heat}) + e(	ext{Mass}) + e(	ext{Pressure})ig)$. At Vent = `12 o'clock`, $G = 0$ and Redux is bit-for-bit silent.
2. **Continuous Bit Depth (`b`):**
   $$r_{\max} = 0.8 + 0.2 \cdot \minig(1,\; e(	ext{Heat}) \cdot e(	ext{Mass}) \cdot e(	ext{Pressure})ig), \quad r = \min\left(r_{\max},\; rac{G}{1.5}ight), \quad b = 16 \cdot \left(rac{1}{8}ight)^r$$
   - `r = 1/3` → **`8.0 bits`**, `r = 2/3` → **`4.0 bits`**, `r = 1.0` → **`2.0 bits`**.
   - If any primary sits at 12 o'clock, $r_{\max} = 0.8$, capping maximum depth at **`3.0 bits`** (enforcing the rule that full 2-bit destruction requires all four controls engaged).
3. **Tap Crossfade:** Tap position = `0.5 + 0.5 * p(Vent)`. Vent Left taps **before Heat** (raw crushed signal); Vent Right taps **after Heat** (dense saturated signal).
4. **State-Specific Pre-Quantiser Shaping:**
   - **Fracture:** Seeded random walk jitter on step thresholds (`±0.45` step) and step size (`±50%`).
   - **Combustion:** High-frequency pre-emphasis above `2 kHz` for bright, dense quantisation noise.
   - **Erosion:** Quantises only the upper band (`> 600 Hz`).
   - **Compaction:** Quantises only the low and low-mid bands (`< 600 Hz`).
   - **Implosion:** Compresses input prior to quantising so decay tails collapse into audible steps.
   - **Rupture:** Hard-clips input prior to quantising so steps ride flat-topped peaks.
5. **Correlation-Aware Level Match:** Redux input receives `1 + G` pre-gain into a soft clip, is RMS-matched (`250 ms` window) to the main path, scaled by $\min(1, G^2)$, and summed via $	ext{sum} / \sqrt{1 + g^2 + 2gho}$ (holding total level within `0.01 dB` across Vent sweeps).

| Gate `G` | Representative Knob State | Effective Bit Depth | Branch Level |
| :--- | :--- | :--- | :--- |
| `0.00` | Vent at 12 o'clock (any primaries) | — | Silent (`-inf`) |
| `0.21` | Vent alone at `40%` | `11.9 bits` | `-27 dB` |
| `0.70` | Vent alone at `80%` | `6.1 bits` | `-6 dB` |
| `0.80` | Vent `80%`, Heat & Mass `75%`, Pressure `0%` | `5.3 bits` | `-4 dB` |
| `1.00` | All four knobs at `80%` | `4.0 bits` | `0 dB` (matched) |
| `1.50` | All four knobs at `100%` (headroom limit) | `2.0 bits` | `0 dB` (matched) |

---

## 6. The Twelve-Hook Influence Matrix (`Influence.h`)

Each primary state (`6` total) exerts a distinct asymmetric influence on each of the other two primaries (`12` directional relationships), updated every `32` samples and smoothed with a `50 ms` one-pole filter:

$$	ext{strength} = \min\Big(1.5,\; 	ext{ratio} 	imes e(	ext{source})^2 	imes 	ext{VentScale} 	imes 	ext{VentSideWeight} 	imes 	ext{TargetGate}\Big)$$

- **Vent Scale:** $0.25 + 0.75 \cdot e(	ext{Vent})^2$ (`0.25` at centre, `1.00` at `80%`, `1.52` at `100%`).
- **Vent Side Weight:** $1 + 0.4 \cdot e(	ext{Vent})$ when Vent matches the source polarity (Vent Left for negative states; Vent Right for positive states), and $\max(0.2,\; 1 - 0.4 \cdot e(	ext{Vent}))$ when opposed.
- **Target Gate:** $\min(1,\; e(	ext{target}) / 0.5)$, fading hooks smoothly over the first `40%` of target travel so 12 o'clock remains bit-for-bit untouched.

| # | Source State | Target | Behaviour at `Strength = 1.0` | Ratio |
| :--- | :--- | :--- | :--- | :--- |
| **1** | **Fracture** (`Heat -`) | **Mass** | Lower/upper crossover corners (`0.08 / 0.30 Hz` walks) and a `150 Hz` low-band allpass (`0.9 Hz` walk) jitter by up to `15%`. | `0.8` |
| **2** | **Combustion** (`Heat +`) | **Mass** | Adds DC-blocked rectified low-band octave copy (`0.4x`) before Mass's saturator for an upper harmonic bass halo. | `1.0` |
| **3** | **Fracture** (`Heat -`) | **Pressure** | Compressor threshold (`0.4 Hz` walk) and clip ceilings (`2.5 Hz` walk) wander by up to `±3 dB` for uneven clipping. | `0.6` |
| **4** | **Combustion** (`Heat +`) | **Pressure** | Compressor/clip knees harden by `60%`, release shortens by `30%`, and negative clip ceiling drops `20%` (lopsided clip). | `1.0` |
| **5** | **Erosion** (`Mass -`) | **Heat** | First-order pre-emphasis shelf boosts up to `+6 dB` above `3 kHz` into Heat's shaper, turning harmonics brittle. | `1.0` |
| **6** | **Compaction** (`Mass +`) | **Heat** | Increases Simmer shaper asymmetry by `+0.10` and engages a post-shaper low-pass down to `6 kHz` (`4 kHz` at `1.5`). | `0.7` |
| **7** | **Erosion** (`Mass -`) | **Pressure** | Blends a `300 Hz` one-pole high-pass into the compressor detector so transients snap on high-frequency energy (level matched). | `0.7` |
| **8** | **Compaction** (`Mass +`) | **Pressure** | Doubles `< 200 Hz` low-band weight in the detector and stretches release by `40%` so heavy bass pumps the compressor (level matched). | `1.0` |
| **9** | **Implosion** (`Pressure -`) | **Heat** | Scales shaper input inversely (`(0.1 / level)^strength`, up to `4x`/`8x`) and level-matches output so harmonic density stays constant as dynamics collapse. | `0.8` |
| **10** | **Rupture** (`Pressure +`) | **Heat** | Fast-vs-slow envelope follower (`1.25` ratio deadband) boosts shaper drive up to `+4 dB` on transients (level matched). | `1.0` |
| **11** | **Implosion** (`Pressure -`) | **Mass** | Applies up to `4 dB` level-dependent low-band gain reduction (`-30` to `-6 dBFS` smoothstep) post-Compaction so weight pinches. | `1.0` |
| **12** | **Rupture** (`Pressure +`) | **Mass** | Soft-clips the low band `3 dB` below its own `120 ms` peak follower so heavy bass tears open dynamically. | `0.8` |
