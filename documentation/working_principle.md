# Working Principle

This document explains, step by step, how the Micro-Grid Phase Fault Logger works, how it separates the different fault types, and what a single-phase prototype can and cannot detect.

---

## 1. Block diagram

```
 ┌──────────────┐   ┌──────────────┐
 │ ZMPT101B     │   │ ACS712-20A   │        (Wokwi: Pot 1 and Pot 2 set the line values,
 │ voltage      │   │ current      │         the ESP32 synthesizes the AC sensor signals)
 └──────┬───────┘   └──────┬───────┘
        │ GPIO34           │ GPIO35
        ▼                  ▼
 ┌─────────────────────────────────────────────────────────────┐
 │ ESP32                                                       │
 │  1 kHz sampling → offset removal → ring buffer (1000)        │
 │        → 4 rolling RMS windows (100/250/500/1000 ms)         │
 │        → every 10 ms: fault detectors (state machines)       │
 │        → event log (millis timestamps) → Serial Monitor      │
 │        → LED driver                                          │
 └───────────────┬──────────────────────────┬──────────────────┘
                 ▼                          ▼
          Green LED (GPIO18)          Red LED (GPIO19)
```

---

## 2. Step-by-step operation

1. **The voltage sensor measures the AC voltage signal.** The ZMPT101B transformer produces a small copy of the line voltage, centred around 1.65 V. In Wokwi, pot 1 sets the line voltage (0 – 300 V) and the ESP32 creates the matching 50 Hz waveform, including a small offset error and random noise.

2. **The current sensor measures the AC current signal.** The ACS712 produces a voltage proportional to the current, centred around the midpoint. In Wokwi, pot 2 sets the load current and the ESP32 creates a 50 Hz current wave that lags the voltage by 18°.

3. **The ESP32 receives the analog signals.** Every 1 ms (1000 samples per second, 20 samples per cycle) one voltage sample and one current sample are taken. A `micros()`-based scheduler keeps the timing exact, and catches up if the loop was busy for a moment.

4. **The program removes the signal offset.** A slow moving average (time constant ≈ 1 s) estimates the DC bias and subtracts it. Only the AC part remains.

5. **The RMS engine calculates voltage and current RMS.** Each sample is squared and added to a running sum. RMS = √(sum / N) × calibration factor.

6. **The rolling window updates continuously.** With each new sample the oldest one is removed from the sum (taken from a 1000-sample ring buffer). Four windows (100, 250, 500, 1000 ms) run **in parallel** on the same data. RMS values are evaluated every 10 ms.

7. **The system compares the measured voltage with the nominal voltage** (220 V) and calculates the deviation in percent.

8. **Voltage sag:** if Vrms < 90 % of nominal (198 V) for 3 evaluations in a row, a **VOLTAGE SAG** is confirmed.

9. **Voltage dropout:** if Vrms < 10 % of nominal (22 V) for 3 evaluations in a row, the event is classified as **VOLTAGE DROPOUT**. Because the RMS falls gradually through the sag zone first, a dropout normally starts as a SAG and is then **upgraded** to DROPOUT.

10. **Overcurrent:** if Irms > 5.0 A for 3 evaluations in a row, an **OVERCURRENT** event is confirmed. (Voltage and current are checked by separate detectors, so a sag and an overcurrent can be active at the same time.)

11. **Fault information is displayed and logged.** At the start of an event the program prints the time, type, Vrms, Irms, sag percentage and the confirmation delay. At the end it prints the duration (end − start), and the minimum or maximum value. Finished events are stored in a 40-entry log (`l` prints it as CSV).

12. **LEDs indicate the status** of the active window: green = normal, green blinking = checking, red = fault, red fast blinking = dropout.

---

## 3. The fault detector (state machine)

```
             abnormal                3 abnormal in a row
   IDLE ───────────────► PENDING ───────────────────────► ACTIVE (event START)
    ▲                       │ normal                         │   │
    │                       ▼                                │   │ SAG and Vrms<22V
    └────────────────────── IDLE                             │   ▼ 3x in a row
    │                                                        │  UPGRADE → DROPOUT
    │          5 normal evaluations in a row (hysteresis)     │
    └────────────────────────────────────────────────────────┘ (event END, logged)
```

* **Confirmation (3 evaluations)** prevents single bad RMS values from creating an alarm.
* **Hysteresis (2 %)** and **5 clear evaluations** prevent the status from "chattering" when the voltage stays close to the limit.
* The **start time** is the first abnormal evaluation, not the confirmation time, so the logged duration is closer to reality.

---

## 4. Voltage sag vs. voltage interruption vs. overcurrent

| Event | What happens | Typical causes | Default rule in this project |
|---|---|---|---|
| **Voltage sag (dip)** | RMS voltage falls but does not disappear (e.g. 220 V → 170 V) | starting of large motors, short circuits elsewhere in the grid, overloaded feeder | 10 % ≤ Vrms < 90 % of nominal |
| **Voltage interruption / dropout** | voltage almost disappears | breaker trip, broken conductor, blown fuse, loss of a phase | Vrms < 10 % of nominal |
| **Swell** | RMS voltage rises above normal | switching off large loads, single-line faults on other phases | Vrms > 110 % |
| **Overcurrent** | the **current** is too high, the voltage may be normal | overload, short circuit downstream, motor locked rotor | Irms > 5 A (example) |

A sag and an interruption are **voltage-quality** problems (they come from the supply side). An overcurrent is a **load** problem (it comes from the consumer side) and is the classic reason for protection devices to trip. The program measures both, so it can tell, for example, whether a sag happened together with an overcurrent (a local overload) or without one (a supply problem).

---

## 5. Single-phase limitation and "phase dropout"

This prototype has **one voltage sensor and one current sensor**. It therefore monitors **one voltage channel only**.

* It **cannot** tell which of the three phases (L1, L2, L3) of a three-phase system has failed.
* In this project, "phase dropout" means **loss of voltage on the monitored line**. It is simulated as a voltage dropout (turning pot 1 to zero).

**How real three-phase monitoring would work:**

1. Use **three voltage sensors** (one ZMPT101B per phase, L1-N, L2-N, L3-N) on three ADC1 inputs (e.g. GPIO32, GPIO33, GPIO36), and optionally three current sensors.
2. Run the same rolling RMS engine for every channel.
3. Report which phase is in sag or dropout ("PHASE L2 DROPOUT").
4. Add three-phase checks: **voltage unbalance** (difference between phases), and **phase sequence** / phase angle (≈120° between phases) using zero-crossing times.
5. Sample all channels close together in time (or use the ESP32 I2S/DMA ADC mode) so that phase angles can be compared.

---

## 6. Why the simulation is still meaningful

Even though Wokwi has no AC source, the ESP32 receives **sample-by-sample AC data** with offset, noise, spikes and notches. The offset removal, the squaring, the rolling sums, the thresholds, the confirmation logic, the logging and the LEDs are exactly the same code that would run with real sensors (`SIMULATION_MODE 0`). Only the source of the samples changes.
