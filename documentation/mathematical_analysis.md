# Mathematical Analysis

This document explains every formula used by the Micro-Grid Phase Fault Logger. Each formula has a short explanation, a list of variables and a numerical example. The last part derives a simple **design rule** for the rolling RMS window size, which answers the research question.

> All thresholds in this project (90 %, 10 %, 110 %, 5 A …) are **configurable example values**. They are inspired by common power-quality definitions (IEC 61000-4-30, EN 50160), but the correct values for a real installation depend on the electrical system, the equipment and the standard that applies.

---

## 1. Signal model and offset removal

The ZMPT101B and the ACS712 cannot output negative voltages. They add a constant bias (offset) to the AC signal, so the ADC sees:

```
ADC(t) = OFFSET + A · sin(2π·f·t) + noise
```

| Symbol | Meaning | Value in this project |
|---|---|---|
| OFFSET | sensor bias in ADC counts | ≈ 2048 (1.65 V); the simulation adds an error of +25 counts |
| A | signal peak in ADC counts | depends on the line voltage |
| f | line frequency | 50 Hz |
| ADC range | 12-bit converter | 0 … 4095 counts = 0 … 3.3 V |

The program estimates the offset with a slow **exponential moving average** and subtracts it:

```
dc[n] = dc[n-1] + α · (ADC[n] − dc[n-1])        α = 1/1024
x[n]  = ADC[n] − dc[n]                          (AC part only)
```

With 1000 samples per second, the time constant is about 1024 samples ≈ 1 s. This is much slower than one 50 Hz cycle (20 ms), so the sine wave is not removed, only the constant bias.

**Example:** ADC = 2073 counts and dc = 2073 counts → x = 0 (the wave crosses zero at that moment).

---

## 2. RMS voltage

```
Vrms = sqrt( (1/N) · Σ v[i]² )        i = 1 … N
```

| Symbol | Meaning |
|---|---|
| v[i] | instantaneous voltage sample after offset removal (in volts) |
| N | number of samples in the window |
| Σ | sum of all squared samples |
| Vrms | root-mean-square voltage: the DC voltage that would give the same heating power |

**Why square?** A sine wave is positive half of the time and negative the other half, so its plain average is zero. Squaring makes every sample positive, averaging gives the mean power, and the square root brings the unit back to volts.

For a pure sine wave: `Vrms = Vpeak / √2`.

**Example 1 (theory):** Vpeak = 311.1 V → Vrms = 311.1 / 1.4142 = **220.0 V**.

**Example 2 (counts):** In this project 1 ADC count = 0.2357 V (`VOLTS_PER_COUNT`). For 220 V RMS the peak is 311.1 / 0.2357 = 1320 counts. A full 50 Hz cycle with 20 samples gives Σx² = 20 × 1320² / 2 = 17 424 000, so

```
RMS(counts) = sqrt(17 424 000 / 20) = 933.4 counts
Vrms        = 933.4 × 0.2357 = 220.0 V
```

---

## 3. RMS current

```
Irms = sqrt( (1/N) · Σ i[i]² )
```

| Symbol | Meaning |
|---|---|
| i[i] | instantaneous current sample after offset removal (in amperes) |
| N | number of samples |
| Irms | RMS current |

`AMPS_PER_COUNT = 0.0122 A/count` comes from the ACS712-20A sensitivity (100 mV/A) after a 2/3 voltage divider (66 mV/A at the ADC) and the ADC step of 3.3 V / 4095 = 0.806 mV.

**Example:** 2 A RMS → peak 2.828 A → 2.828 / 0.0122 = 232 counts peak → RMS = 232 / √2 = 164 counts → 164 × 0.0122 = **2.00 A**.

---

## 4. Voltage sag percentage

```
Sag (%) = ((Vnominal − Vmeasured) / Vnominal) × 100
```

| Symbol | Meaning |
|---|---|
| Vnominal | nominal (declared) voltage, here 220 V |
| Vmeasured | measured RMS voltage |
| Sag (%) | how deep the voltage has fallen, in percent of nominal |

**Example:** Vmeasured = 170 V → Sag = (220 − 170) / 220 × 100 = **22.7 %**.
The sag threshold is 90 % of nominal (198 V), so a sag is reported when Sag > 10 %.

---

## 5. Voltage deviation

```
Deviation (%) = ((Vmeasured − Vnominal) / Vnominal) × 100
```

It has a sign: negative means under-voltage, positive means over-voltage.

| Vmeasured | Deviation | Classification (default thresholds) |
|---|---|---|
| 230 V | +4.5 % | NORMAL |
| 250 V | +13.6 % | SWELL (> +10 %) |
| 190 V | −13.6 % | SAG (< −10 %) |
| 15 V | −93.2 % | DROPOUT (Vrms < 10 % of nominal = 22 V) |

---

## 6. Rolling RMS

A rolling (moving) RMS uses only the **last N samples**. When a new sample arrives, the oldest sample leaves the window. The program does **not** add up N squares every time. It keeps a running sum:

```
S[n]    = S[n−1] + x[n]² − x[n−N]²
RMS[n]  = sqrt( S[n] / N ) × scale
```

| Symbol | Meaning |
|---|---|
| S[n] | sum of the last N squared samples |
| x[n] | newest sample |
| x[n−N] | sample that leaves the window (read from a 1000-sample ring buffer) |
| scale | `VOLTS_PER_COUNT` or `AMPS_PER_COUNT` |

S is stored as a 64-bit **integer**, so the sum never drifts because of rounding errors. One ring buffer serves all four windows (100, 250, 500, 1000 samples); each window just reads its "oldest" sample at a different position. The RMS value and the fault detectors are evaluated every 10 ms.

**Example:** N = 250. If S = 217 800 000 counts² then RMS = sqrt(217 800 000 / 250) = 933.4 counts = 220.0 V.

**Window length vs. number of cycles at 50 Hz:**

| Window | Samples (1 kHz) | 50 Hz cycles |
|---|---|---|
| 100 ms | 100 | 5 |
| 250 ms | 250 | 12.5 |
| 500 ms | 500 | 25 |
| 1000 ms | 1000 | 50 |

250 ms is not a whole number of cycles, but this is not a problem: v² repeats every **half** cycle (10 ms), and 250 ms is exactly 25 half-cycles. So all four windows contain whole periods of v² and the RMS of a steady sine wave has no ripple. A window that is not a multiple of 10 ms (for example 105 ms) would show a small ripple. If the grid frequency drifts (e.g. 49.8 Hz), a small ripple appears in every window; it is largest for the shortest window.

---

## 7. Fault duration

```
Fault Duration = Fault End Time − Fault Start Time
```

| Symbol | Meaning |
|---|---|
| Fault Start Time | `millis()` time of the **first** abnormal RMS evaluation |
| Fault End Time | `millis()` time of the **first** normal evaluation after the fault (with hysteresis) |

**Example:** start = 12 050 ms, end = 15 250 ms → duration = **3200 ms**.

A rolling window "smears" time, so the measured duration is a little longer than the real one. For a step sag from 220 V to 170 V the analysis below gives an error of about +0.15 × N. The experiment measured +20 ms (100 ms window) up to +162 ms (1000 ms window).

---

## 8. Fault confirmation (anti-false-alarm rule)

A fault is confirmed only after **3 consecutive abnormal evaluations** (`CONFIRM_EVALS = 3`). The evaluations come every 10 ms, so the third one arrives 20 ms after the first. A fault is cleared only after **5 consecutive normal evaluations** (40 ms), and with **hysteresis**:

| Fault | Starts when | Ends when |
|---|---|---|
| SAG | Vrms < 90 % (198 V) | Vrms ≥ 92 % (202.4 V) |
| DROPOUT | Vrms < 10 % (22 V) | Vrms ≥ 92 % |
| SWELL | Vrms > 110 % (242 V) | Vrms ≤ 108 % (237.6 V) |
| OVERCURRENT | Irms > 5.0 A | Irms ≤ 4.5 A |

Hysteresis stops the status from jumping between FAULT and NORMAL when the value stays close to the threshold.

---

## 9. How fast does a rolling window react? (detection-time formula)

Assume the line suddenly drops from Vnominal to `r · Vnominal` (r = remaining fraction). After a time t (t < N), a part t/N of the window contains the new low samples:

```
(RMS(t) / Vnominal)² = 1 − (t/N) · (1 − r²)
```

The alarm threshold is `k · Vnominal` (k = 0.9 for a sag). The RMS crosses the threshold when

```
t_cross = N · (1 − k²) / (1 − r²)
```

Then the confirmation adds about 20 ms (plus up to 10 ms of evaluation timing):

```
t_detect ≈ N · (1 − k²) / (1 − r²) + 20 ms
```

**Example – sag 220 V → 170 V:** r = 0.773, r² = 0.597, k² = 0.81

```
(1 − k²) / (1 − r²) = 0.19 / 0.403 = 0.471
```

| Window N | Theory t_detect | Simulation result |
|---|---|---|
| 100 ms | 0.471 × 100 + 20 = 67 ms | 66 ms |
| 250 ms | 0.471 × 250 + 20 = 138 ms | 140 ms |
| 500 ms | 0.471 × 500 + 20 = 256 ms | 256 ms |
| 1000 ms | 0.471 × 1000 + 20 = 491 ms | 484 ms |

The formula and the simulation agree. **Detection time grows linearly with the window size.**

**Dropout classification** needs RMS < 0.1 × Vnominal, i.e. (1 − t/N) < 0.01, so t ≈ 0.99 N. This is why a complete dropout is first reported as a SAG and then upgraded to DROPOUT after almost one full window (121 ms, 271 ms, 519 ms, 1015 ms in the simulation).

**Overcurrent 2 A → 8 A** (threshold 5 A): (5² − 2²)/(8² − 2²) = 21/60 = 0.35 → t ≈ 0.35 N + 20 ms → 55, 108, 195, 370 ms (simulation: 56, 106, 196, 374 ms).

---

## 10. When does a short disturbance trigger an alarm?

A disturbance of length D (shorter than the window) lowers the window's mean square to a minimum of

```
(RMS_min / Vnominal)² = 1 − (D/N) · (1 − r²)
```

An alarm happens if this goes below k²:

```
D > N · (1 − k²) / (1 − r²)      ⇔      N < D · (1 − r²) / (1 − k²)
```

### 10.1 Noise notch (should NOT give an alarm)

A 30 ms notch to zero (r = 0): `N < 30 / 0.19 = 158 ms` gives a (false) alarm.
→ the 100 ms window gives false alarms, the 250 ms window does not.

### 10.2 Short real sag (SHOULD give an alarm)

A 150 ms sag to 160 V (r = 0.727, 1 − r² = 0.471): `N < 150 × 0.471 / 0.19 = 372 ms` detects it.
→ 100 ms and 250 ms detect it, 500 ms and 1000 ms miss it.

### 10.3 Design rule

Let `D_noise` be the longest line-noise disturbance that must be ignored, and `D_fault` the shortest real fault that must be detected. Then a good window satisfies:

```
D_noise / (1 − k²)  <  N  <  D_fault · (1 − r²) / (1 − k²)
```

With the assumptions of this project (D_noise = 30 ms notch to zero, D_fault = 150 ms sag to 160 V, k = 0.9):

```
158 ms  <  N  <  372 ms
```

Only the **250 ms** window lies inside this range. This is the mathematical reason why 250 ms gave the best balance in the experiment. If the line noise is longer (e.g. notches up to 60 ms → N > 316 ms) the range becomes 316 ms < N < 372 ms, and the 250 ms window starts to give false alarms. The best window therefore depends on the noise of the real line and on the shortest fault that must be caught.

---

## 11. Apparent power (extra)

The serial output shows Vrms and Irms. Apparent power can be calculated as `S = Vrms × Irms` (VA). Example: 220 V × 2 A = 440 VA. Real power needs the phase angle (P = S × cos φ); in the simulation the current lags by 18°, so cos φ = 0.95 and P ≈ 418 W.
