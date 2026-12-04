# Micro-Grid Phase Fault Logger: Detecting Voltage Sag and Phase Dropouts in AC Lines

| | |
|---|---|
| **Student** | Abdullaev Mardonbek |
| **Group** | EEAIR-25 |
| **Topic** | Micro-Grid Phase Fault Logger: Detect Voltage Sag and Phase Dropouts in AC Lines |
| **Checked by** | Mrs. Tauheed Khan |

**Course:** Electronics and Robotics Engineering — Project Report
**Platform:** ESP32 DevKit V1, simulated in Wokwi
**Type of study:** design and simulation study (no mains-voltage hardware was used)

---

## Abstract

This project designs and simulates a low-cost electrical monitoring system that detects voltage sags, voltage dropouts (loss of voltage), voltage swells and overcurrent on a single AC line. An ESP32 samples a voltage channel (ZMPT101B) and a current channel (ACS712) at 1 kHz, removes the sensor offset, and calculates rolling RMS values over four window sizes in parallel (100, 250, 500 and 1000 ms). A state-machine detector with a three-step confirmation and hysteresis classifies faults and logs them with `millis()` timestamps and durations. Because the Wokwi simulator has no AC source and no ZMPT101B/ACS712 parts, two potentiometers set the line voltage and load current, and the firmware synthesizes the sensor waveforms including noise. A built-in experiment compared the four window sizes under normal operation, noise spikes, short notches, sags, dropouts and overcurrent. In this simulation, the 250 ms window was the only one with zero false alarms and zero missed faults, with a mean sag detection time of 140 ms. A simple analytical rule shows why, and also shows that the best window depends on the duration of the line noise and of the shortest fault that must be detected. All results are simulation results, not real measurements.

---

## 1. Introduction

Small electrical networks such as micro-grids, workshops, solar-battery systems and laboratories often have weak supply conditions. Large motors, inverters and switching operations can cause **voltage sags** (short reductions of the RMS voltage), **interruptions** (almost complete loss of voltage) and **overcurrents**. These events can reset computers, stop motors, damage equipment and make troubleshooting difficult, because they are short and often not noticed by people.

A **fault logger** records such events with their time, magnitude and duration. Commercial power-quality analysers can do this, but they are expensive. A microcontroller with low-cost sensors can provide a simple, educational alternative.

The core measurement in such a device is the **RMS (root-mean-square) value**, calculated over a moving window of samples. The length of this window is a key design parameter: a short window reacts quickly, but it is also more sensitive to noise; a long window is stable, but slow. This trade-off is the subject of the research question.

## 2. Problem Statement

A logger must detect real faults quickly and reliably, but it must **not** create alarms for normal line noise such as switching spikes or very short notches. Too many false alarms make the log useless, and too many missed events make it dangerous. The rolling RMS window size directly controls this balance, but there is no single "correct" value for every installation. A clear, measurable comparison is needed.

In addition, the project must be built and tested safely: students should not connect mains voltage to a breadboard. The system must therefore be demonstrated in simulation, in a way that is still technically realistic.

## 3. Research Question

> **What rolling RMS window size balances detection speed and false alarms during line noise?**

Sub-questions:
1. How does detection time change with the window size?
2. How many false alarms does each window produce under small fluctuations, noise spikes and short notches?
3. Does a long window miss short real faults?

## 4. Objectives

1. Monitor voltage (ZMPT101B) and current (ACS712).
2. Calculate voltage and current RMS values using the RMS formula.
3. Implement a rolling RMS algorithm that updates continuously.
4. Detect voltage sag, voltage dropout (simulated phase loss), voltage swell and overcurrent.
5. Display measurements in the Serial Monitor.
6. Log fault events with timestamp, Vrms, Irms, type and duration.
7. Indicate normal and fault states with LEDs.
8. Compare rolling RMS window sizes of 100, 250, 500 and 1000 ms and answer the research question.

## 5. Materials and Components

| Component | Role | Simulation substitute |
|---|---|---|
| ESP32 DevKit V1 | 12-bit ADC sampling, RMS calculation, detection, logging | Wokwi `wokwi-esp32-devkit-v1` |
| ZMPT101B module | isolated AC voltage measurement | Potentiometer 1 (set-point 0–300 V) + synthesized waveform |
| ACS712-20A | Hall-effect AC current measurement (100 mV/A) | Potentiometer 2 (set-point 0–10 A) + synthesized waveform |
| Green and red LEDs + 2 × 220 Ω | normal / fault indication | same |
| Push button | injects a 30 ms glitch (noise test) | same |
| Breadboard, jumper wires | physical connections | direct wires in `diagram.json` |

Details and datasheet values are given in `component_specifications.md`.

## 6. Circuit Design

| Signal | ESP32 pin | Notes |
|---|---|---|
| Voltage sensor (pot 1 SIG / ZMPT101B OUT) | GPIO34 (ADC1_CH6) | input-only, 0–3.3 V |
| Current sensor (pot 2 SIG / ACS712 via 2/3 divider) | GPIO35 (ADC1_CH7) | input-only, 0–3.3 V |
| Green LED (NORMAL) | GPIO18 → 220 Ω → LED → GND | ≈ 5.9 mA |
| Red LED (FAULT) | GPIO19 → 220 Ω → LED → GND | ≈ 5.9 mA |
| NOISE button | GPIO4 → button → GND | internal pull-up |
| Sensor supply | 3V3 | potentiometers |
| Ground | GND.1, GND.2 | common ground |

ADC1 pins were chosen because ADC2 cannot be used together with Wi-Fi, which keeps the design ready for an IoT extension. All signals stay within 0–3.3 V. The circuit diagram is shown in `images/circuit_diagram.svg`, and a screenshot of the running Wokwi simulation in `images/wokwi_simulation.svg`.

![Wokwi simulation](../images/wokwi_simulation.svg)

## 7. Methodology

### 7.1 Signal acquisition and simulation
The firmware samples at **1 kHz** (20 samples per 50 Hz cycle) using a `micros()` scheduler. In simulation mode, each sample is produced as

```
ADC = 2048 + offset error + A·sin(2π·50·t) + Gaussian noise (+ spike / notch when injected)
```

where A follows the potentiometer set-point. The current lags by 18° (PF 0.95), and the load is resistive (current proportional to voltage). In hardware mode (`SIMULATION_MODE 0`) the same pins are read directly. Everything after this point is identical in both modes.

### 7.2 Signal processing
1. **Offset removal:** exponential moving average (α = 1/1024, τ ≈ 1 s).
2. **Rolling RMS:** a 1000-sample ring buffer and four 64-bit integer running sums of squares (one per window). Each new sample adds x² and removes the square of the sample that leaves each window.
3. **Evaluation** every 10 ms: RMS = √(S/N) × calibration constant.

### 7.3 Fault detection
Thresholds (configurable): sag < 90 % (198 V), dropout < 10 % (22 V), swell > 110 % (242 V), overcurrent > 5 A. A fault is confirmed after **3 consecutive** abnormal evaluations and cleared after **5 consecutive** normal evaluations with **2 % hysteresis**. A sag that falls below 10 % is upgraded to a dropout. Each event stores start time (first abnormal evaluation), detection time, end time, duration, Vrms and Irms values.

### 7.4 Experiment design
A scripted, repeatable test (fixed random seed) feeds 173 s of simulated data through all four windows at once:

* **Phase A** — 20 s of normal operation with Gaussian noise and slow ±1.5 % drift;
* **Phase B** — 20 impulsive spike bursts of 5–15 ms (±1–2 × nominal peak);
* **Phase C** — 20 notches of 10–30 ms (voltage reduced to 0–50 %);
* **Phases D–H** — five trials each of a 2 s sag to 170 V, a 150 ms sag to 160 V, a 2 s dropout, a 200 ms dropout and a 2 s overcurrent (2 → 8 A).

Disturbances in phases B and C (≤ 30 ms) are defined as **line noise that should be ignored**; disturbances of ≥ 150 ms are **real faults that must be logged**. (This is a project-specific definition; IEC 61000-4-30 counts even half-cycle dips.) The metrics are detection time, false alarms, missed detections, and SD / peak-to-peak of Vrms in phase A. The experiment was run inside Wokwi, and repeated on a PC build of the same code with other seeds and noise assumptions to check robustness.

## 8. Mathematical Calculations

**RMS:** `Vrms = √((1/N) Σ v[i]²)`, `Irms = √((1/N) Σ i[i]²)`.
Example: Vpeak = 311.1 V → Vrms = 311.1/√2 = 220.0 V.

**Calibration:** `VOLTS_PER_COUNT = 424.26 V / 1800 counts = 0.2357 V/count`; `AMPS_PER_COUNT = 0.806 mV / 66 mV/A = 0.0122 A/count`.

**Sag:** `Sag% = (Vn − Vm)/Vn × 100`. Example: 170 V → 22.7 %.
**Deviation:** `Dev% = (Vm − Vn)/Vn × 100`. Example: 250 V → +13.6 % (swell).
**Duration:** `T = T_end − T_start`. Example: 15 250 − 12 050 = 3200 ms.

**Detection time of a rolling window** for a step to r·Vn with threshold k·Vn:

```
t_detect ≈ N · (1 − k²)/(1 − r²) + 20 ms
```

For 220 → 170 V (r = 0.773, k = 0.9): factor = 0.19/0.403 = 0.471 → 67, 138, 256, 491 ms for N = 100, 250, 500, 1000 ms.

**Alarm condition for a short disturbance** of duration D: `N < D·(1 − r²)/(1 − k²)`.
* 30 ms notch to zero: N < 158 ms gives a false alarm.
* 150 ms sag to 160 V: N < 372 ms detects it.
* **Design rule:** `D_noise/(1 − k²) < N < D_fault·(1 − r²)/(1 − k²)` → **158 ms < N < 372 ms**.

Full derivations: `mathematical_analysis.md`.

## 9. Software Implementation

The single file `sketch.ino` (≈ 1000 lines, no external libraries) is organised in sections:

| Section | Content |
|---|---|
| 1–7 | configuration: mode, pins, thresholds, sampling, calibration, simulation, logging |
| 8 | data types: `FaultEvent`, `Detector` (state machine), `RmsWindow`, `Analyzer` (offset removal + rolling sums), `LineSimulator` (waveform generator) |
| 10–11 | helper functions, `reportFault()`, serial output (status line, event log in CSV) |
| 12 | LED logic (green = normal, green blink = checking, red = fault, red fast blink = dropout) |
| 13 | inputs: serial commands, push button, potentiometers |
| 14 | the experiment (`e` command) with automatic scoring and verdict |
| 15 | `setup()` and `loop()` with the 1 kHz scheduler |

The code was compiled and run successfully in the Wokwi ESP32 simulator; it ran at about 100 % real-time speed.

## 10. Experimental Results

*All values are simulation results (Wokwi run, seed 20261204).*

| Window | Sag detection | Dropout first alarm / classified | Overcurrent detection | False alarms (normal/spikes/notches) | Short 150 ms sags detected | Vrms SD |
|---|---|---|---|---|---|---|
| 100 ms | 66 ms | 45 / 121 ms | 56 ms | 0 / 12 / 8 = **20** | 5/5 | 1.57 V |
| 250 ms | 140 ms | 75 / 271 ms | 106 ms | 0 / 0 / 0 = **0** | **5/5** | 1.49 V |
| 500 ms | 256 ms | 123 / 519 ms | 196 ms | 0 / 0 / 0 = **0** | 0/5 | 1.39 V |
| 1000 ms | 484 ms | 221 / 1015 ms | 374 ms | 0 / 0 / 0 = **0** | 0/5 | 1.23 V |

All four windows detected every 2 s sag, 2 s dropout, 200 ms dropout and overcurrent. Only the 100 ms window classified the 200 ms dropouts as DROPOUT (the others logged them as SAG). Measured sag durations were longer than the real 2000 ms by +20, +40, +76 and +162 ms respectively.

**Robustness checks (PC build of the same code):** with three other random seeds, 250 ms was again the only window with no false alarms and no missed faults. With notches up to 60 ms, the 250 ms window produced 6 false alarms and 500 ms became the best window. With a 100 ms confirmation delay, the 100 ms window still produced 7 false alarms.

A chart is provided in `images/window_comparison.svg`.

## 11. Discussion

**Speed.** Detection time increases linearly with the window, as predicted by the formula (difference between theory and simulation ≤ 7 ms). The 1000 ms window needs about half a second to detect a deep sag and a full second to classify a dropout, which is too slow for many applications.

**False alarms.** The 100 ms window produced 12 false swells from spike bursts and 8 false sags from notches. In a short window, the energy of a 15 ms burst or a 30 ms notch is a large part of the total, so the RMS crosses the ±10 % thresholds. In a 250 ms window the same disturbance is diluted 2.5 times more. Small random fluctuations caused no false alarms for any window, because their size (≈ 0.7 % SD) is far below the 10 % thresholds.

**Missed faults.** The long windows (500 and 1000 ms) missed all 150 ms sags. This is an important finding: a long window is not only slower; it can make the logger **blind** to short real events, because they are averaged away.

**Stability.** Longer windows gave smoother readings, but the difference was small (1.57 V vs. 1.23 V), because most variation was real slow drift that all windows follow.

**Answer to the research question.** In this simulation, **the 250 ms window gives the best balance**: zero false alarms, zero missed faults, and a 140 ms sag detection time. The design rule `158 ms < N < 372 ms` explains why it is the only suitable candidate among the four. However, the answer is **conditional**: when the line noise is longer (e.g. 60 ms notches), the lower limit rises above 250 ms and a 500 ms window becomes better, at the cost of missing short sags. The method (measure the noise duration and decide the shortest relevant fault, then apply the rule) is therefore more general than the single number.

**Single-phase limitation.** With one voltage sensor, the system detects loss of voltage on the monitored line only. It cannot identify which phase of a three-phase system failed. Three voltage sensors, per-phase RMS engines, unbalance calculation and phase-angle checking would be required for true phase-loss detection.

## 12. Limitations

1. **Simulation only:** the sensor signals are synthesized; the noise model (Gaussian noise, drift, spikes, notches) is simplified and has no harmonics or frequency variation.
2. **Ideal ADC in Wokwi:** the real ESP32 ADC is noisy and non-linear and needs calibration.
3. **Single-phase:** no identification of the failed phase; no unbalance or phase-sequence detection.
4. **Small number of trials:** five per fault type; no confidence intervals.
5. **Project-specific definitions:** "noise ≤ 30 ms" and "faults ≥ 150 ms" are design assumptions; standards such as IEC 61000-4-30 use half-cycle RMS and other rules.
6. **Volatile log:** events are stored in RAM (40 entries) and lost at reset; real time (date/clock) is not available, only `millis()`.
7. **Safety:** real ZMPT101B/ACS712 hardware connects to dangerous voltages and requires proper enclosures, isolation and qualified supervision.

## 13. Conclusion

A complete single-phase fault logger was designed and simulated on an ESP32. It measures voltage and current, calculates rolling RMS values in four parallel windows, detects sags, dropouts, swells and overcurrent with confirmation and hysteresis, logs events with timestamps and durations, and shows the status with LEDs. The code compiles and runs in Wokwi in real time.

The rolling RMS window experiment showed a clear trade-off: short windows are fast but produce false alarms from line noise; long windows are stable but slow and can miss short real faults. Under the noise and fault assumptions of this study, a **250 ms window** with a 20 ms confirmation gave the best balance (0 false alarms, 0 missed faults, 140 ms sag detection). A simple analytical design rule reproduced this result and showed that the optimal window depends on the duration of the line noise and of the shortest fault of interest.

Future work should validate the results with isolated real hardware and a calibrated power-quality reference, extend the system to three phases, add an SD card and a real-time clock for permanent logging, and test adaptive or dual-window detection (a fast window for dropouts and a slower window for sags).

---

## References

1. IEC 61000-4-30, *Electromagnetic compatibility (EMC) – Part 4-30: Testing and measurement techniques – Power quality measurement methods.*
2. EN 50160, *Voltage characteristics of electricity supplied by public electricity networks.*
3. IEC 61000-4-4, *Electrical fast transient/burst immunity test.*
4. Espressif Systems, *ESP32 Technical Reference Manual* and *ESP32 Datasheet.*
5. Allegro MicroSystems, *ACS712 Fully Integrated, Hall-Effect-Based Linear Current Sensor IC – Datasheet.*
6. ZMPT101B voltage transformer / module datasheet (manufacturer: Qingxian Zeming Langxi Electronic).
7. Wokwi Documentation, https://docs.wokwi.com
