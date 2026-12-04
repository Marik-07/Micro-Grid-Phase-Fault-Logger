# Rolling RMS Window Experiment — Results

> ⚠️ **All values in this document are SIMULATION results.** They were produced by the firmware's built-in experiment (`e` command) running in the Wokwi ESP32 simulator, using a software model of the line and its noise. They are **not** measurements on a real power line. Real results depend on the real noise, the real sensors and the ADC.

**Research question:** *What rolling RMS window size balances detection speed and false alarms during line noise?*

---

## 1. Method

### 1.1 What is compared
Four rolling RMS windows run **at the same time on the same samples**: **100 ms, 250 ms, 500 ms and 1000 ms**. All other settings are identical:

| Setting | Value |
|---|---|
| Sampling rate | 1000 Hz (20 samples per 50 Hz cycle) |
| RMS evaluation period | 10 ms |
| Confirmation | 3 consecutive abnormal evaluations |
| Clear | 5 consecutive normal evaluations + 2 % hysteresis |
| Thresholds | sag < 198 V (90 %), dropout < 22 V (10 %), swell > 242 V (110 %), overcurrent > 5 A |
| Nominal values | 220 V, 2 A |

### 1.2 Test script (173 s of simulated line data, fixed random seed 20261204)

| Phase | Condition | Purpose | Count |
|---|---|---|---|
| A | Normal voltage with small random fluctuations (Gaussian ADC noise σ = 12 counts ≈ 2.8 V, slow drift ±1.5 %) — 20 s | false alarms, stability | – |
| B | **Short electrical noise spikes:** bursts of 5–15 ms, ±1–2 × nominal peak (similar to EFT bursts in IEC 61000-4-4) | false alarms | 20 bursts |
| C | **Short notches / glitches:** 10–30 ms, voltage reduced to 0–50 % | false alarms | 20 notches |
| D | **Sudden voltage sag:** 220 V → 170 V for 2 s | detection speed | 5 trials |
| E | **Short real sag:** 220 V → 160 V for 150 ms | missed detections | 5 trials |
| F | **Complete voltage dropout:** 0 V for 2 s | detection speed | 5 trials |
| G | **Short dropout:** 0 V for 200 ms | classification | 5 trials |
| H | **Overcurrent:** 2 A → 8 A for 2 s | detection speed | 5 trials |

### 1.3 Definitions
* **Detection time** = confirmed alarm time − fault onset time (mean of 5 trials).
* **False alarm** = any confirmed alarm that does not belong to a real fault (phases A, B, C).
* **Missed detection** = a real fault with no alarm.
* **Stability** = standard deviation (SD) and peak-to-peak (p-p) of Vrms during phase A.
* **Line noise vs. real fault** (a design choice of this project): disturbances shorter than about 40 ms are treated as *noise that should be ignored*; disturbances of 150 ms or more are *real faults that must be logged*. Note that IEC 61000-4-30 uses half-cycle RMS and counts even 10 ms dips as events; this project deliberately targets longer, sustained events.

---

## 2. Results (Wokwi run)

### Table 1 — Detection speed (ms, mean of 5 trials) — *simulation results*

| Window | Sag 220→170 V | Dropout: first alarm | Dropout: classified as DROPOUT | Overcurrent 2→8 A | Duration error (2 s sag) |
|---|---|---|---|---|---|
| 100 ms | **66** (5/5) | **45** (5/5) | **121** (5/5) | **56** (5/5) | +20 ms |
| 250 ms | 140 (5/5) | 75 (5/5) | 271 (5/5) | 106 (5/5) | +40 ms |
| 500 ms | 256 (5/5) | 123 (5/5) | 519 (5/5) | 196 (5/5) | +76 ms |
| 1000 ms | 484 (5/5) | 221 (5/5) | 1015 (5/5) | 374 (5/5) | +162 ms |

### Table 2 — False alarms, short faults and stability — *simulation results*

| Window | False alarms: normal | spikes | notches | **Total** | Short sag 150 ms detected | Short dropout 200 ms: alarm / as DROPOUT | Vrms SD | Vrms p-p |
|---|---|---|---|---|---|---|---|---|
| 100 ms | 0 | 12 | 8 | **20** | 5/5 | 5/5 / 5/5 | 1.57 V | 7.02 V |
| 250 ms | 0 | 0 | 0 | **0** | **5/5** | 5/5 / 0/5 | 1.49 V | 6.50 V |
| 500 ms | 0 | 0 | 0 | **0** | **0/5** | 5/5 / 0/5 | 1.39 V | 6.21 V |
| 1000 ms | 0 | 0 | 0 | **0** | **0/5** | 5/5 / 0/5 | 1.23 V | 5.42 V |

### Summary table (the format requested for the report)

| Window size | Sag detection time | False alarms | Missed short faults | Measurement stability (SD) | Behaviour |
|---|---|---|---|---|---|
| 100 ms | 66 ms | 20 | 0 | 1.57 V (least stable) | fastest, but reacts to noise |
| 250 ms | 140 ms | 0 | 0 | 1.49 V | **balanced** |
| 500 ms | 256 ms | 0 | 5 (150 ms sags) | 1.39 V | stable, misses short sags |
| 1000 ms | 484 ms | 0 | 5 (150 ms sags) | 1.23 V (most stable) | slow, best averaging |

![Window comparison](../images/window_comparison.svg)

The firmware's automatic verdict for this run was:
```
Best balance in THIS simulated test: 250 ms window (false alarms + missed faults = 0, mean sag detection 140 ms)
```

### Robustness checks (same firmware, compiled on a PC with the same code)

| Variation | Result |
|---|---|
| Different random seeds (3 seeds) | 100 ms: 18–23 false alarms; 250 ms: 0 false alarms, 0 missed → **250 ms** best each time |
| Notches up to **60 ms** (instead of 30 ms) | 250 ms now has **6** false alarms; 500 ms has 0 false alarms but misses the 5 short sags → **500 ms** best (by 1 point) |
| Shortest real sag = **300 ms** (instead of 150 ms) | 500 ms now also detects all sags; 250 ms still best because it is faster |
| Confirmation 10 evaluations (≈ 100 ms) instead of 3 | 100 ms window still has 7 false alarms (from spikes) and is not faster than 250 ms with short confirmation → **250 ms** best |

*(The PC build and the Wokwi build gave the same values except the 100 ms notch count: 5 on PC, 8 in Wokwi. The small difference comes from floating-point rounding on different processors.)*

---

## 3. Analysis

### 3.1 Detection speed
Detection time grows almost **linearly** with the window length. The theory in `mathematical_analysis.md` (t ≈ 0.471 N + 20 ms for a 170 V sag) predicts 67 / 138 / 256 / 491 ms, very close to the measured 66 / 140 / 256 / 484 ms. Doubling the window doubles the delay.

For a complete dropout, the first alarm (as a SAG) comes quickly (45 – 221 ms), but the **classification as DROPOUT** needs almost a full window (121 – 1015 ms), because the RMS must fall below 10 % of nominal.

### 3.2 False alarms
* **Normal operation with small fluctuations:** no window gave a false alarm. The thresholds (±10 %) are far from the normal variation (SD ≈ 1.5 V ≈ 0.7 %).
* **Noise spikes:** only the **100 ms** window gave false alarms (12 false **swells**). A 15 ms burst adds a lot of energy to a short window; in a 250 ms window the same energy is diluted 2.5 times more and stays below 110 %.
* **Notches:** only the **100 ms** window gave false alarms (8 false sags). The formula `N < D / 0.19` says a notch to zero of D = 30 ms causes an alarm in windows shorter than 158 ms.

### 3.3 Missed detections
The **500 ms** and **1000 ms** windows missed every 150 ms sag. In a long window, a short sag is averaged with a lot of normal voltage, so the RMS never reaches the 198 V threshold (the formula gives N < 372 ms for detection). This is the main weakness of long windows: they are not only slow, they can be **blind** to short real events.

### 3.4 Stability
Longer windows give smoother RMS values (SD 1.57 V → 1.23 V). The improvement is small here because most of the variation in phase A is the slow ±1.5 % "real" line drift, which every window follows. Random sample noise is already averaged well even in 100 ms (100 samples).

### 3.5 Which window gives the best balance?
Within this simulation, **250 ms** is the only window that has:
* **zero false alarms** (normal, spikes and notches), **and**
* **zero missed faults** (including the short 150 ms sags),
* with a detection time of about **140 ms**, roughly 3.5 × faster than the 1000 ms window.

The mathematical design rule (`mathematical_analysis.md`, section 10) explains this:

```
D_noise / 0.19  <  N  <  D_fault · (1 − r²) / 0.19
     158 ms     <  N  <  372 ms          →  only 250 ms fits
```

**But 250 ms is not "always" the best.** The robustness checks show that the best window depends on the line:
* If the line noise contains longer notches (up to 60 ms), the lower limit moves to 316 ms, and **500 ms** becomes the better choice — at the price of missing short sags.
* If only faults longer than 300 ms matter, both 250 ms and 500 ms are acceptable.
* If fast protection is needed (e.g. < 100 ms), a 100 ms window can be used only together with stronger filtering (longer confirmation or spike rejection), and it will still be more sensitive to noise.

**Conclusion:** For a line with short noise up to about 30 ms and real faults of at least 150 ms, a **250 ms rolling RMS window** with a 3-evaluation confirmation gives the best balance between detection speed and false alarms. The firmware uses it as the default (`DEFAULT_WINDOW = 1`).

---

## 4. How to reproduce

1. Start the Wokwi simulation.
2. Click in the Serial Monitor input line, type `e` and press Enter.
3. Wait a few seconds: Table 1, Table 2, a CSV block and the verdict are printed.
4. Copy the CSV lines into a spreadsheet to make your own charts.
5. To test other assumptions, change in `runExperiment()` e.g. the notch duration (`10 + sched.nextRand() % 21`), or `CONFIRM_EVALS`, and run `e` again.

## 5. Limitations of this experiment
* The noise model (Gaussian noise, drift, spikes, notches) is simplified. Real grids also have harmonics, frequency variation and sensor non-linearity.
* 5 trials per fault type give a mean value, not a statistical confidence interval.
* The ideal ADC in Wokwi has no non-linearity and no extra noise.
* Results must be confirmed with real, isolated hardware and a calibrated reference instrument before they are used for a real installation.
