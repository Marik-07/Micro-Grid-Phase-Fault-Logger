# Component Specifications

This file describes every component: what it does, how it works, its important specifications, and how the **real** part differs from the **simulated** part used in Wokwi.

> Values are typical datasheet / module values. Always check the datasheet of the exact module you buy, because modules from different sellers can differ.

---

## 1. ESP32 DevKit V1 — microcontroller and ADC processing unit

**Function:** reads the two sensor signals with its ADC, calculates the rolling RMS values, detects faults, writes the event log to the Serial Monitor and drives the LEDs.

**Operating principle:** The ESP32 contains a 12-bit SAR (successive-approximation) ADC. It compares the input voltage with an internal reference step by step and returns a number from 0 to 4095. The program samples every 1 ms (1 kHz), which gives 20 samples per 50 Hz cycle.

| Specification | Value |
|---|---|
| CPU | Dual-core Xtensa LX6, up to 240 MHz |
| RAM | 520 KB SRAM (this project uses about 20 KB for buffers and logs) |
| Logic level | 3.3 V (inputs are **not** 5 V tolerant) |
| ADC | 12-bit SAR, ADC1 (GPIO32–39) and ADC2 |
| ADC input range | about 0 – 3.1/3.3 V with 11 dB attenuation |
| Pins used | GPIO34, GPIO35 (ADC1, input-only), GPIO18, GPIO19 (LED outputs), GPIO4 (button) |
| Supply | 5 V via USB, on-board 3.3 V regulator |

**Why GPIO34 and GPIO35?** They belong to ADC1. ADC2 cannot be used while Wi-Fi is on, so ADC1 keeps the design ready for a future Wi-Fi version. GPIO34/35 are input-only, which is perfect for analog inputs.

**Real vs. simulated:** The real ESP32 ADC is noisy (a few counts) and non-linear near 0 V and near 3.3 V, so a real build needs calibration (or the `esp_adc_cal` functions). Wokwi's ADC is ideal and linear.

---

## 2. ZMPT101B AC voltage sensor module

**Function:** converts the AC line voltage into a small, safe AC signal that the ESP32 can read.

**Operating principle:** The module contains a small precision **voltage transformer** (ZMPT101B, 2 mA : 2 mA). A series resistor turns the line voltage into a small primary current; the transformer copies it to the secondary side with galvanic isolation. An op-amp (usually LM358) amplifies the signal and adds a DC offset of VCC/2, so the output swings around the middle of the supply. A trimmer potentiometer sets the gain.

| Specification | Typical value |
|---|---|
| Input voltage | up to about 250 V AC |
| Rated current (transformer) | 2 mA |
| Isolation | transformer isolation (check module rating, typically ≥ 3 kV) |
| Supply | 5 V – 30 V (module); use 3.3 V or a divider so the output fits the ESP32 range |
| Output | analog sine wave centred at VCC/2, amplitude set by trimmer |
| Linearity | good (about 0.2 % within the rated range) |

**In this project:** `PIN_VOLTAGE_SENSOR = 34`. The output must stay between 0 and 3.3 V. Adjust the trimmer so that the maximum expected voltage gives less than ±1.6 V around the 1.65 V midpoint, then calibrate `VOLTS_PER_COUNT` with a true-RMS meter.

**Real vs. simulated:** Wokwi has no ZMPT101B. **Potentiometer 1** sets the "line voltage" (0 – 300 V RMS). The ESP32 then **synthesizes** the signal the ZMPT101B would produce:
`ADC = 2048 + 25 (offset error) + amplitude · sin(2π·50·t) + noise`. The rest of the program cannot tell the difference, because it receives the same kind of samples.

⚠️ **Safety:** the high-voltage side of a real ZMPT101B is connected to mains. It must be inside an insulated enclosure and handled only by qualified people. This project does not connect anything to mains.

---

## 3. ACS712 Hall-effect current sensor

**Function:** measures the AC load current without breaking the isolation between the power circuit and the electronics.

**Operating principle:** The current flows through a copper conductor inside the chip. The current creates a magnetic field. A **Hall-effect** sensor measures this field and produces a voltage proportional to the current. At 0 A the output is VCC/2 (2.5 V at 5 V supply); positive current increases the output, negative current decreases it.

| Specification | ACS712-05B | ACS712-20A | ACS712-30A |
|---|---|---|---|
| Range | ±5 A | ±20 A | ±30 A |
| Sensitivity | 185 mV/A | 100 mV/A | 66 mV/A |
| Zero-current output | VCC/2 = 2.5 V | 2.5 V | 2.5 V |
| Supply | 5 V | 5 V | 5 V |
| Bandwidth | 80 kHz | 80 kHz | 80 kHz |
| Isolation | 2.1 kV RMS | 2.1 kV RMS | 2.1 kV RMS |

**In this project:** the **ACS712-20A** is chosen, because the demonstration uses up to 8 A. Its output (0 – 5 V, centred at 2.5 V) is too high for the ESP32, so a **voltage divider** (e.g. 10 kΩ / 20 kΩ, ratio 2/3) brings it to 0 – 3.3 V centred at 1.65 V. The sensitivity at the ADC becomes 66 mV/A → `AMPS_PER_COUNT = 0.0122 A`.

**Real vs. simulated:** **Potentiometer 2** sets the "load current at nominal voltage" (0 – 10 A RMS). The ESP32 synthesizes a 50 Hz current wave that lags the voltage by 18° (power factor 0.95). The simulated load is **resistive**: when the voltage falls, the current falls in proportion (`SIM_LOAD_FOLLOWS_VOLT = true`). That is why the current goes to 0 A in a dropout and to about 1.55 A in a 170 V sag.

---

## 4. Potentiometers (simulation substitutes)

**Function:** give an adjustable DC voltage (0 – 3.3 V) to the ADC pins. In Wokwi they act as "set-point knobs" for the line voltage and the load current.

**Operating principle:** a resistive track between VCC and GND with a sliding contact (SIG). The SIG voltage is proportional to the knob position.

| Item | Value |
|---|---|
| Wokwi part | `wokwi-potentiometer` (pins GND, SIG, VCC) |
| Initial position | `value` attribute 0 – 1023 (pot 1 = 750 → 220 V, pot 2 = 205 → 2.0 A) |
| Mapping pot 1 | 0 – 4095 counts → 0 – 300 V RMS |
| Mapping pot 2 | 0 – 4095 counts → 0 – 10 A RMS |

**Important difference:** a potentiometer produces a **DC** level, not an AC wave. Reading it directly would give a constant value with RMS = the DC level, which is not realistic. This is why the program uses the pot only as a set-point and generates the AC waveform in software.

---

## 5. LEDs — visual fault indication

| LED | GPIO | Meaning |
|---|---|---|
| Green | 18 | ON = normal; blinking = abnormal value is being checked (not yet confirmed) |
| Red | 19 | ON = confirmed fault (sag, swell, overcurrent); fast blinking = DROPOUT |

**Operating principle:** a light-emitting diode emits light when forward current flows from anode (A) to cathode (C). Typical forward voltage: red ≈ 2.0 V, green ≈ 2.1 – 3.0 V.

---

## 6. Resistors — LED current limiting

Each LED has a **220 Ω** series resistor.

```
I_LED = (V_GPIO − V_F) / R = (3.3 V − 2.0 V) / 220 Ω ≈ 5.9 mA
```

This is bright enough and well below the ESP32 GPIO limit (about 20 mA recommended per pin).

---

## 7. Push button (noise injection)

A momentary push button on GPIO4 with the internal pull-up resistor (`INPUT_PULLUP`). Released = HIGH, pressed = LOW. Each press injects a **30 ms voltage glitch** into the simulated line. It is used to show that a short window gives false alarms while longer windows ignore the glitch.

---

## 8. Breadboard and jumper wires

**Breadboard:** a solderless board with connected rows of spring contacts. The two long rails are used for 3.3 V and GND; the short rows hold the resistors, LEDs and button.

**Jumper wires:** male-male wires that connect the ESP32 pins to the breadboard rows.

**In Wokwi:** the parts are wired directly in `diagram.json` (no breadboard part), because direct wires are easier to read and avoid breadboard-hole mistakes. Electrically it is the same circuit. For the physical build, put the ESP32 across the centre gap of the breadboard and use the rails for 3.3 V and GND.

Good practice for the colours (used in the Wokwi diagram): red = 3.3 V, black = GND, orange = voltage signal, violet = current signal, green/red = LED lines, blue = button.

---

## 9. Summary: real build vs. Wokwi simulation

| Item | Real hardware | Wokwi simulation |
|---|---|---|
| Voltage sensor | ZMPT101B on GPIO34 | Pot 1 on GPIO34 + software sine wave |
| Current sensor | ACS712-20A + 2/3 divider on GPIO35 | Pot 2 on GPIO35 + software sine wave |
| Noise | real line noise, ADC noise | software model: Gaussian noise, slow fluctuation, spikes, notches |
| Code setting | `#define SIMULATION_MODE 0` | `#define SIMULATION_MODE 1` |
| Calibration | needed (`VOLTS_PER_COUNT`, `AMPS_PER_COUNT`) | already matched |
| Mains voltage | must be isolated and handled by qualified people | none — completely safe |
