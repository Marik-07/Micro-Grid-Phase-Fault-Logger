# ⚡ Micro-Grid Phase Fault Logger
### Detect Voltage Sag and Phase Dropouts in AC Lines — ESP32 + Wokwi simulation

![Platform](https://img.shields.io/badge/platform-ESP32-blue) ![Simulator](https://img.shields.io/badge/simulator-Wokwi-green) ![Libraries](https://img.shields.io/badge/external%20libraries-none-lightgrey) ![Safety](https://img.shields.io/badge/mains%20voltage-NOT%20used-red)

| | |
|---|---|
| **Student** | Abdullaev Mardonbek |
| **Group** | EEAIR-25 |
| **Project topic** | Micro-Grid Phase Fault Logger: Detect Voltage Sag and Phase Dropouts in AC Lines |
| **Checked by** | Mrs. Tauheed Khan |

> ⚠️ **Safety first:** this is a **low-voltage educational simulation**. Never connect AC mains voltage directly to the ESP32, a breadboard or any Wokwi component.

---

## 1. Project Title
**Micro-Grid Phase Fault Logger: Detect Voltage Sag and Phase Dropouts in AC Lines**

## 2. Project Overview
An ESP32 monitors one AC line with a **ZMPT101B** voltage sensor and an **ACS712** current sensor. It samples both signals 1000 times per second, removes the sensor offset, and calculates **rolling RMS** values in **four window sizes at the same time** (100, 250, 500, 1000 ms). A fault detector with confirmation and hysteresis recognises **voltage sag, voltage dropout (simulated phase loss), voltage swell and overcurrent**, logs every event with a `millis()` timestamp and duration, and shows the status with a green and a red LED.

Wokwi has no AC source and no ZMPT101B/ACS712 parts, so **two potentiometers** set the line voltage and load current, and the ESP32 **synthesizes the AC sensor waveforms** (with offset and noise). The signal processing is exactly the code that would run with real sensors.

A built-in **experiment** (`e` command) compares the four window sizes and answers the research question with numbers.

## 3. Research Question
> **What rolling RMS window size balances detection speed and false alarms during line noise?**

**Short answer (simulation results):** under this project's noise model, **250 ms** gave the best balance — 0 false alarms, 0 missed faults, 140 ms sag detection. The best window depends on the line's noise, see [Section 17](#17-data-analysis).

## 4. Problem Statement
Short supply problems (sags, interruptions, overloads) can reset or damage equipment, but they are hard to notice. A logger must detect them **fast** and **reliably**, without filling the log with **false alarms** from normal line noise. The rolling RMS window length controls this trade-off, and the right value is not obvious. The system must also be demonstrated **safely**, without mains voltage.

## 5. Project Objectives
1. Monitor voltage (ZMPT101B) and current (ACS712).
2. Calculate voltage RMS and current RMS.
3. Implement a rolling RMS algorithm.
4. Detect voltage sags.
5. Detect phase dropouts / loss-of-voltage events.
6. Detect abnormal current (overcurrent) — and voltage swells.
7. Display measurements in the Serial Monitor.
8. Log fault events with timestamps and durations.
9. Show normal / fault status with LEDs.
10. Compare rolling RMS window sizes (100 / 250 / 500 / 1000 ms).

## 6. Component Specifications

| Component | Function | Key specs | In Wokwi |
|---|---|---|---|
| ESP32 DevKit V1 | MCU + 12-bit ADC | 240 MHz dual core, 3.3 V logic, ADC1 on GPIO32–39 | `wokwi-esp32-devkit-v1` |
| ZMPT101B module | isolated AC voltage sensor | ≤ 250 V AC input, 2 mA transformer, output centred at VCC/2 | Potentiometer 1 + software sine |
| ACS712-20A | Hall-effect current sensor | ±20 A, 100 mV/A, 2.5 V at 0 A, 5 V supply, 2.1 kV isolation | Potentiometer 2 + software sine |
| Potentiometers ×2 | simulated sensor set-points | 0–3.3 V → 0–300 V and 0–10 A | `wokwi-potentiometer` |
| LEDs (green, red) | status indication | ≈ 2 V forward voltage | `wokwi-led` |
| Resistors 220 Ω ×2 | LED current limit | ≈ 5.9 mA per LED | `wokwi-resistor` |
| Push button | injects a 30 ms glitch | INPUT_PULLUP | `wokwi-pushbutton` |
| Breadboard + jumpers | physical build | – | direct wires |

**Real vs. simulated:** real sensors give an AC signal around a DC offset; a potentiometer only gives a DC level. Therefore the firmware reads the pots as *set-points* and generates `2048 + offset error + A·sin(2π·50·t) + noise`. Set `#define SIMULATION_MODE 0` to read real sensors on the same pins.
➡️ Full details: [`documentation/component_specifications.md`](documentation/component_specifications.md)

## 7. Circuit Diagram

### Wokwi simulation (screenshot)
![Wokwi simulation running](images/wokwi_simulation.svg)

*The simulation running in Wokwi: line voltage reduced by Pot 1, the red FAULT LED is on (GPIO19 = OUT High) and the green NORMAL LED is off (GPIO18 = OUT Low).*

### Wiring diagram
![Circuit diagram](images/circuit_diagram.svg)

The Wokwi circuit is defined in [`diagram.json`](diagram.json) (tested in Wokwi).

## 8. Pin Configuration

| Signal | ESP32 pin | Wire | Notes |
|---|---|---|---|
| Voltage sensor (Pot 1 SIG / ZMPT101B OUT) | **GPIO34** (D34, ADC1_CH6) | orange | input-only ADC1 pin |
| Current sensor (Pot 2 SIG / ACS712 OUT via 2/3 divider) | **GPIO35** (D35, ADC1_CH7) | violet | input-only ADC1 pin |
| Green LED (NORMAL) | **GPIO18** → 220 Ω → LED A; LED C → GND | green | active HIGH |
| Red LED (FAULT) | **GPIO19** → 220 Ω → LED A; LED C → GND | red | active HIGH |
| NOISE push button | **GPIO4** → button → GND | blue | INPUT_PULLUP, active LOW |
| Potentiometer supply | **3V3** | red | 3.3 V only |
| Ground | **GND.1 / GND.2** | black | all grounds common |
| Serial Monitor | TX0 / RX0 | – | 115200 baud |

No pin conflicts: no strapping pins for analog inputs, no ADC2 (keeps Wi-Fi possible), no flash pins.

## 9. System Architecture

```
 Pot1/ZMPT101B ─► GPIO34 ─┐
                          ├─► 1 kHz sampling ─► offset removal ─► ring buffer (1000 samples)
 Pot2/ACS712   ─► GPIO35 ─┘                                            │
                                                  ┌────────────────────┴──────────────────┐
                                                  ▼        ▼         ▼          ▼
                                               RMS 100  RMS 250   RMS 500   RMS 1000 ms
                                                  │  every 10 ms: fault detectors          │
                                                  ▼                                       ▼
                                  active window ─► LEDs + event log      all windows ─► status / experiment
```

## 10. Working Principle
1. The voltage sensor measures the AC voltage (Wokwi: synthesized from pot 1).
2. The current sensor measures the AC current (Wokwi: synthesized from pot 2).
3. The ESP32 samples both signals every 1 ms.
4. A slow moving average removes the DC offset.
5. Each sample is squared and added to running sums → RMS.
6. The rolling windows update with every sample (oldest sample removed).
7. Vrms is compared with the nominal 220 V.
8. Vrms < 198 V (90 %) → **VOLTAGE SAG**.
9. Vrms < 22 V (10 %) → **VOLTAGE DROPOUT** (a sag is upgraded when it falls this low).
10. Irms > 5 A → **OVERCURRENT**.
11. Events are printed and logged (start, detection, end, duration, Vrms, Irms).
12. LEDs show the status of the active window.

**Sag vs. interruption vs. overcurrent:** a *sag* is a reduced voltage (supply problem), an *interruption/dropout* is an almost complete loss of voltage, and *overcurrent* is an excessive load current (load problem) that can happen with normal voltage.

**Single-phase limitation:** one voltage sensor watches **one** line. The system cannot say which of three phases failed; "phase dropout" is simulated as a loss of voltage on this line. Real three-phase monitoring needs **three voltage sensors** (L1, L2, L3), one RMS engine per phase, and unbalance / phase-angle checks.
➡️ [`documentation/working_principle.md`](documentation/working_principle.md)

## 11. Mathematical Formulas

| Quantity | Formula | Example |
|---|---|---|
| RMS voltage | `Vrms = √( (1/N) Σ v[i]² )` | Vpeak 311.1 V → 220.0 V |
| RMS current | `Irms = √( (1/N) Σ i[i]² )` | Ipeak 2.83 A → 2.00 A |
| Sag | `Sag% = (Vn − Vm)/Vn × 100` | 170 V → 22.7 % |
| Deviation | `Dev% = (Vm − Vn)/Vn × 100` | 250 V → +13.6 % |
| Rolling RMS | `S[n] = S[n−1] + x[n]² − x[n−N]²`, `RMS = √(S/N)` | N = 250 samples |
| Fault duration | `T = T_end − T_start` | 15 250 − 12 050 = 3200 ms |
| Detection time | `t ≈ N·(1 − k²)/(1 − r²) + 20 ms` | 170 V sag, N = 250 → 138 ms |

Thresholds are configurable examples (inspired by IEC 61000-4-30 / EN 50160). Real limits depend on the electrical system and standards.
➡️ [`documentation/mathematical_analysis.md`](documentation/mathematical_analysis.md)

## 12. Rolling RMS Algorithm
* One **1000-sample ring buffer** per channel stores offset-free samples (int16).
* Each window keeps a **64-bit integer** sum of squares, so it never drifts.
* New sample: for each window subtract the square of the sample that leaves (index `head − N`), store the new sample, add its square.
* Every **10 ms**: `RMS = sqrt(sum / N) × VOLTS_PER_COUNT` (or `AMPS_PER_COUNT`).
* Cost: a few integer operations per window per sample — four windows run easily at 1 kHz.

## 13. Fault Detection Logic

| Fault | Start condition | Clear condition |
|---|---|---|
| VOLTAGE SAG | Vrms < 198 V for 3 evaluations | Vrms ≥ 202.4 V for 5 evaluations |
| VOLTAGE DROPOUT | Vrms < 22 V for 3 evaluations (or upgrade from SAG) | Vrms ≥ 202.4 V for 5 evaluations |
| VOLTAGE SWELL | Vrms > 242 V for 3 evaluations | Vrms ≤ 237.6 V for 5 evaluations |
| OVERCURRENT | Irms > 5.0 A for 3 evaluations | Irms ≤ 4.5 A for 5 evaluations |

LEDs: **green ON** = normal · **green blinking** = checking · **red ON** = fault · **red fast blink** = dropout.

## 14. Source Code Explanation
[`sketch.ino`](sketch.ino) is one file with numbered sections:

| Section | What it does |
|---|---|
| 1–7 Configuration | `SIMULATION_MODE`, pins, thresholds, window sizes, confirmation, calibration, noise model |
| 8 Data types | `FaultEvent`, `Detector` (state machine), `RmsWindow`, `Analyzer` (offset + rolling sums), `LineSimulator` (AC waveform + noise) |
| 10 `reportFault()` | prints START / UPGRADE / END messages and stores finished events |
| 11 Serial output | help, status line (all 4 windows), event log as CSV |
| 12 `updateLeds()` | LED states |
| 13 Inputs | serial commands, NOISE button, potentiometer set-points |
| 14 `runExperiment()` | scripted 173 s test through all windows, scoring, tables, CSV, verdict |
| 15 `setup()` / `loop()` | initialisation and 1 kHz `micros()` scheduler |

**Serial commands:** `1`–`4` select window 100/250/500/1000 ms · `n` noise on/off · `s` 15 ms spike burst · `g` 30 ms glitch · `e` experiment · `l` log · `c` clear · `p` pause status · `h` help.

## 15. Wokwi Simulation Instructions
1. Open https://wokwi.com/projects/new/esp32
2. **diagram.json** tab → select all → paste [`diagram.json`](diagram.json).
3. **sketch.ino** tab → select all → paste [`sketch.ino`](sketch.ino).
4. No libraries needed ([`libraries.txt`](libraries.txt) is comments only).
5. Press ▶. The green LED turns on and status lines appear (≈ 220 V, 2 A).
6. Turn pot 1 to ≈ 170 V (sag), to 0 (dropout); turn pot 2 to ≈ 8 A (overcurrent).
7. Type `e` in the Serial Monitor to run the window experiment.

➡️ Beginner tutorial (what you should see at every step) and a teacher demo script: [`documentation/wokwi_tutorial.md`](documentation/wokwi_tutorial.md)

### Example Serial Monitor output (simulation)
```
[    7.0 s] Vrms= 169.6 V (-22.9%) Irms= 1.55 A | win  250 ms | VOLTAGE SAG      | 100:SAG 250:SAG 500:SAG 1000:SAG | set 170 V 2.00 A

>>> [t=    12290 ms] FAULT UPGRADE  VOLTAGE SAG -> VOLTAGE DROPOUT  (Vrms = 9.2 V)

<<< [t=    15250 ms] FAULT END  VOLTAGE DROPOUT  duration = 3200 ms  (start 12050 -> end 15250 ms)
    min Vrms = 2.5 V (max sag 98.9 %)   Irms at detection = 1.71 A
```

## 16. Experimental Results
> ⚠️ **Illustrative simulation results** from the firmware's experiment in Wokwi (seed 20261204). **Not real measurements.**

| Window | Sag detection (ms) | Dropout classified (ms) | Overcurrent (ms) | False alarms | Short 150 ms sags detected | Vrms SD (V) |
|---|---|---|---|---|---|---|
| 100 ms | **66** | **121** | **56** | 20 (12 spikes, 8 notches) | 5/5 | 1.57 |
| 250 ms | 140 | 271 | 106 | **0** | **5/5** | 1.49 |
| 500 ms | 256 | 519 | 196 | **0** | 0/5 | 1.39 |
| 1000 ms | 484 | 1015 | 374 | **0** | 0/5 | **1.23** |

![Window comparison](images/window_comparison.svg)

➡️ [`documentation/experimental_results.md`](documentation/experimental_results.md)

## 17. Data Analysis
* **Speed:** detection time grows linearly with N (theory `0.471·N + 20 ms` matches within 7 ms).
* **False alarms:** only the 100 ms window was fooled by 15 ms spike bursts (false swells) and 30 ms notches (false sags).
* **Missed faults:** 500 and 1000 ms windows averaged away every 150 ms sag.
* **Stability:** longer windows are smoother, but the gain is small.
* **Design rule:** `D_noise/(1−k²) < N < D_fault·(1−r²)/(1−k²)` → `158 ms < N < 372 ms` → only **250 ms** fits.
* **It depends:** with notches up to 60 ms the range becomes 316–372 ms and **500 ms** wins (250 ms then had 6 false alarms). So the method matters more than one number.

## 18. Real-World Applications
* Power-quality logging in micro-grids, solar + battery systems and workshops
* Finding the cause of random equipment resets (sags) or nuisance breaker trips (overcurrent)
* Generator / UPS changeover monitoring (dropout detection and duration)
* Teaching RMS, signal processing and power quality in the lab
* Basis for an IoT energy monitor (Wi-Fi ready: only ADC1 pins are used)

## 19. Advantages
* Very low cost; no external libraries
* Four windows compared live on the same data
* Exact integer rolling sums (no drift), 1 kHz sampling, 10 ms decisions
* Confirmation + hysteresis → fewer false alarms and no chattering
* Same code for simulation and real sensors (`SIMULATION_MODE`)
* Reproducible built-in experiment with automatic scoring and CSV output

## 20. Limitations
* Single-phase: cannot identify which of three phases failed
* Simulated waveforms and a simplified noise model (no harmonics, no frequency drift)
* Wokwi ADC is ideal; the real ESP32 ADC needs calibration
* Log is in RAM (40 events), lost at reset; no real-time clock
* Thresholds and the noise/fault definitions are example values, not certified settings
* Not a certified protection or measurement device

## 21. Safety Considerations
* **Never** connect mains to the ESP32, a breadboard or jumper wires.
* A real ZMPT101B and ACS712 have a mains side: use a closed, insulated enclosure, correct creepage distances, fuses, and qualified supervision.
* Prefer testing with a low-voltage isolated transformer (e.g. 9–12 V AC) during development.
* Power the ESP32 from an isolated USB supply or laptop on battery when measuring.
* Keep the ACS712 output ≤ 3.3 V at the ESP32 (voltage divider).

## 22. Future Improvements
* Three voltage sensors for true **three-phase** phase-loss, unbalance and phase-sequence detection
* SD card + RTC (DS3231) for permanent logs with date and time
* Wi-Fi/MQTT dashboard and alarm notifications
* **Dual-window detector**: fast window for dropouts, slower window for sags
* Half-cycle RMS (IEC 61000-4-30 style) and harmonic analysis (FFT)
* ADC calibration with `esp_adc_cal`, DMA/I2S sampling for higher rates
* OLED display and buzzer

## 23. Conclusion
The project delivers a working, simulated fault logger that measures RMS voltage and current, detects sags, dropouts, swells and overcurrent, logs events with timestamps and durations, and shows the status with LEDs. The experiment shows the trade-off clearly: **short windows are fast but noisy, long windows are stable but slow and can miss short faults.** Under the assumptions of this study, a **250 ms rolling RMS window** gave the best balance between detection speed and false alarms, and a simple design rule explains when another window would be better.

---

## Repository structure
```
Micro-Grid-Phase-Fault-Logger/
├── README.md
├── diagram.json            ← Wokwi circuit
├── sketch.ino              ← ESP32 firmware
├── libraries.txt           ← no external libraries
├── documentation/
│   ├── working_principle.md
│   ├── mathematical_analysis.md
│   ├── component_specifications.md
│   ├── experimental_results.md
│   ├── wokwi_tutorial.md   ← beginner tutorial + teacher demo
│   └── academic_report.md  ← full university report
└── images/
    ├── circuit_diagram.svg
    ├── wokwi_simulation.svg
    └── window_comparison.svg
```

**Author:** Abdullaev Mardonbek, group EEAIR-25 · **Checked by:** Mrs. Tauheed Khan

*Educational project. All experimental values are simulation results.*
