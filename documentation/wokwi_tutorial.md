# Wokwi Step-by-Step Tutorial and Demonstration Guide

*Abdullaev Mardonbek · EEAIR-25 · checked by Mrs. Tauheed Khan*

This guide is written for beginners. Follow the steps in order. For every step you can see **what you should see on the screen**.

You need only a web browser. No account is required to run the simulation (an account is needed only if you want to **save** the project on Wokwi).

---

## Part A — Build and run the simulation

### Step 1 — Open Wokwi
Go to **https://wokwi.com**.
**You should see:** the Wokwi home page with a list of boards (Arduino, ESP32, Raspberry Pi Pico …).

### Step 2 — Create a new ESP32 project
Click **ESP32** and then the **ESP32** template in "Start from scratch" (or open https://wokwi.com/projects/new/esp32 directly).
**You should see:** the editor on the left with two tabs, **sketch.ino** and **diagram.json**, and the simulation area on the right with an ESP32 board and a green ▶ button.

### Step 3 — Add the required components
You do **not** need to add parts one by one, because Step 7 pastes the complete circuit. For learning, these are the parts the circuit contains (blue **+** button → search):
* 1 × ESP32 DevKit V1 (`wokwi-esp32-devkit-v1`)
* 2 × Potentiometer (`wokwi-potentiometer`)
* 2 × LED (green and red)
* 2 × Resistor 220 Ω
* 1 × Pushbutton

**You should see:** (only if you add them by hand) each part appears in the simulation area.

### Step 4 — Configure the potentiometers
Also done automatically by `diagram.json`:
* Pot 1 `value = 750` → 750/1023 of 3.3 V → **220 V** line voltage
* Pot 2 `value = 205` → 205/1023 of 3.3 V → **2.0 A** load current

**You should see:** after Step 7, pot 1's knob is at about ¾ and pot 2's knob at about ⅕.

### Step 5 — Connect all wires
Also done by `diagram.json`. The connections are:

| From | To | Wire colour | Purpose |
|---|---|---|---|
| Pot 1 SIG | ESP32 **D34** | orange | voltage signal |
| Pot 2 SIG | ESP32 **D35** | violet | current signal |
| Pot 1 VCC, Pot 2 VCC | ESP32 **3V3** | red | 3.3 V supply |
| Pot 1 GND, Pot 2 GND | ESP32 **GND.2** | black | ground |
| ESP32 **D18** | R1 (220 Ω) → green LED anode (A) | green | NORMAL LED |
| ESP32 **D19** | R2 (220 Ω) → red LED anode (A) | red | FAULT LED |
| Green & red LED cathodes (C) | ESP32 **GND.1** | black | ground |
| Button pin 1 | ESP32 **D4** | blue | noise button |
| Button pin 2 | ESP32 **GND.1** | black | ground |
| ESP32 TX0 / RX0 | Serial Monitor | – | serial output/input |

### Step 6 — Open diagram.json
Click the **diagram.json** tab.
**You should see:** a short JSON text describing the default ESP32.

### Step 7 — Paste the complete circuit configuration
Select all text (Ctrl+A / Cmd+A), delete it, and paste the full content of this repository's **`diagram.json`**.
**You should see:** the simulation area now shows the ESP32, two blue potentiometers below it, two resistors, a red LED (FAULT), a green LED (NORMAL) and a yellow NOISE button, with coloured wires. If the drawing is small or off-screen, click the simulation area and press **F** (Fit).

![Wokwi simulation](../images/wokwi_simulation.svg)

### Step 8 — Open sketch.ino
Click the **sketch.ino** tab.

### Step 9 — Paste the complete Arduino code
Select all (Ctrl+A), delete, and paste the full content of **`sketch.ino`**.
**You should see:** about 1000 lines of code starting with the project title comment. Check that the line `#define SIMULATION_MODE 1` is there.

### Step 10 — Configure libraries (if required)
No external library is needed. You can open the **Library Manager** tab and confirm it is empty, or create a file `libraries.txt` with only the comment lines from this repository.
**You should see:** no libraries listed. That is correct.

### Step 11 — Start the simulation
Click the green **▶ Start the simulation** button.
**You should see:** first a short "Compiling…" message (10–30 s the first time), then the board starts. Both LEDs light for 0.3 s (self-test), then only the **green LED** stays on.

### Step 12 — Open the Serial Monitor
The Serial Monitor opens automatically below the circuit.
**You should see:**
```
================ MICRO-GRID PHASE FAULT LOGGER ================
Mode: SIMULATION (potentiometers) | Nominal 220 V | Sag < 198 V | Dropout < 22 V | Swell > 242 V | OC > 5.0 A
Sampling 1000 Hz | RMS evaluated every 10 ms | confirm: 3 evaluations (20 ms) | clear: 5 evaluations (40 ms)
Commands: 1/2/3/4 = window 100/250/500/1000 ms | n = noise on/off
          s = spike burst | g = 30 ms glitch | e = run window experiment
          l = event log  | c = clear log | p = pause status | h = help
Button (GPIO4) = 30 ms glitch. Pot 1 = line voltage, Pot 2 = load current.
Active window: 250 ms
===============================================================

[    2.1 s] Vrms= 218.7 V ( -0.6%) Irms= 1.99 A | win  250 ms | NORMAL           | 100:OK 250:OK 500:OK 1000:OK | set 220 V 2.00 A
```

### Step 13 — Change the potentiometer values
Click on pot 1 (left) and drag the knob, or click it and use the **← / →** keys (fine) and **Page Up / Page Down** (coarse).
**You should see:** "set … V" at the end of each status line follows the knob; Vrms follows it after a short delay (the window length).

### Step 14 — Observe voltage and current measurements
Read the status line once per second:
* `Vrms` / `Irms` — the RMS values of the **active** window (250 ms by default)
* `(+0.5%)` — deviation from 220 V
* `100:OK 250:OK 500:OK 1000:OK` — the state of all four windows
* `set 220 V 2.00 A` — the "true" values set by the knobs

**You should see:** Vrms moves by about ±1–3 V around 220 V. This is the simulated small random fluctuation.

### Step 15 — Demonstrate a voltage sag
Turn pot 1 down until "set" shows about **170 V** (knob ≈ 58 %).
**You should see:** a `FAULT START … VOLTAGE SAG` message, the green LED turns off and the **red LED turns on**. The status column shows `VOLTAGE SAG`. Turn the knob back to ≈ 220 V: a `FAULT END` message with the **duration** appears and the green LED returns.

### Step 16 — Demonstrate a voltage dropout
Turn pot 1 fully to the left (**0 V**, or click the pot and press **Home**).
**You should see:** first `FAULT START … VOLTAGE SAG`, then `FAULT UPGRADE VOLTAGE SAG -> VOLTAGE DROPOUT`. The red LED **blinks fast**. Irms also falls to ≈ 0 A (the simulated load loses its supply). Return the knob to 220 V to end the event.

### Step 17 — Demonstrate overcurrent
Keep pot 1 at 220 V. Turn pot 2 up until "set" shows about **8 A** (knob ≈ 80 %).
**You should see:** `FAULT START … OVERCURRENT  Irms = … A (limit 5.00 A)` and the red LED on. Turn pot 2 back to 2 A to end it.

### Step 18 — Compare rolling RMS window sizes
1. **Live comparison:** click the input line at the bottom of the Serial Monitor, type `1` and press Enter → the active window is now 100 ms. Press the yellow **NOISE** button (or type `g`).
   **You should see:** the 100 ms window reports a short `VOLTAGE SAG` (≈ 90 ms long) — a **false alarm** caused by a 30 ms glitch. The status line shows `100:SAG 250:OK 500:OK 1000:OK`. Type `2` (250 ms) and press the button again: **no alarm**.
2. **Type `s`** to inject a 15 ms spike burst: on the 100 ms window it can cause a false **SWELL**; the 250 ms window ignores it.
3. **Full experiment:** type `e` and press Enter.
   **You should see:** after a few seconds, two tables, a CSV block and the line
   `Best balance in THIS simulated test: 250 ms window …`
4. Type `l` to print the event log as CSV, `c` to clear it.

---

## Part B — Demonstration scenario for the teacher (about 5 minutes)

The values below are **illustrative** and come from the default configuration: nominal 220 V, sag threshold 198 V (90 %), dropout threshold 22 V (10 %), overcurrent threshold 5 A, active window 250 ms. The load is modelled as resistive, so in a sag the current drops in proportion to the voltage (≈ 1.55 A at 170 V). The exact numbers and timestamps change a little from run to run.

| Stage | Pot 1 (voltage) | Pot 2 (current) | Expected Vrms | Expected Irms | Status | Green LED | Red LED |
|---|---|---|---|---|---|---|---|
| 1 Normal | 220 V | 2 A | ≈ 220 V | ≈ 2.0 A | NORMAL | ON | OFF |
| 2 Sag | 170 V | 2 A | ≈ 170 V | ≈ 1.55 A | VOLTAGE SAG | OFF | ON |
| 3 Dropout | 0 V | 2 A | ≈ 3 V (noise) | ≈ 0.08 A | VOLTAGE DROPOUT | OFF | fast blink |
| 4 Overcurrent | 220 V | 8 A | ≈ 220 V | ≈ 8.0 A | OVERCURRENT | OFF | ON |
| 5 Noise test | 220 V | 2 A | glitch | – | 100 ms: false SAG / 250 ms: NORMAL | – | – |
| 6 Experiment | – | – | – | – | type `e` | – | – |

**Suggested talking points:**
1. *Stage 1:* "The ESP32 samples 1000 times per second and calculates four rolling RMS values in parallel."
2. *Stage 2:* "Vrms fell below 90 % of nominal; after three confirmations (20 ms) the fault is logged with a millis() timestamp."
3. *Stage 3:* "Loss of voltage is first seen as a sag and upgraded to dropout when Vrms < 10 %. With one sensor we can only see that **this** line is lost; a three-phase system needs three sensors."
4. *Stage 4:* "Current is checked by a separate detector, so overcurrent is detected even when the voltage is normal."
5. *Stage 5:* "A 30 ms glitch fools the 100 ms window but not the 250 ms window. This is the false-alarm side of the research question."
6. *Stage 6:* "The experiment shows the trade-off with numbers: 100 ms is fastest but has 20 false alarms; 500 and 1000 ms miss short sags; 250 ms has no false alarms and no missed faults."

### Example Serial Monitor output (simulation)

```
[    2.5 s] Vrms= 217.6 V ( -1.1%) Irms= 1.98 A | win  250 ms | NORMAL           | 100:OK 250:OK 500:OK 1000:OK | set 220 V 2.00 A

>>> [t=     6170 ms] FAULT START #1  VOLTAGE SAG  (window 250 ms)
    Vrms = 192.9 V (sag 12.3 %)   Irms = 1.75 A
    abnormal since t=6150 ms, confirmed after 20 ms

[    7.0 s] Vrms= 169.6 V (-22.9%) Irms= 1.55 A | win  250 ms | VOLTAGE SAG      | 100:SAG 250:SAG 500:SAG 1000:SAG | set 170 V 2.00 A

<<< [t=     9190 ms] FAULT END  VOLTAGE SAG  duration = 3040 ms  (start 6150 -> end 9190 ms)
    min Vrms = 168.7 V (max sag 23.3 %)   Irms at detection = 1.75 A

>>> [t=    12070 ms] FAULT START #2  VOLTAGE SAG  (window 250 ms)
    Vrms = 188.0 V (sag 14.6 %)   Irms = 1.71 A
    abnormal since t=12050 ms, confirmed after 20 ms

>>> [t=    12290 ms] FAULT UPGRADE  VOLTAGE SAG -> VOLTAGE DROPOUT  (Vrms = 9.2 V)

[   13.0 s] Vrms=   3.0 V (-98.6%) Irms= 0.08 A | win  250 ms | VOLTAGE DROPOUT  | 100:DROP 250:DROP 500:DROP 1000:SAG | set 0 V 2.00 A

<<< [t=    15250 ms] FAULT END  VOLTAGE DROPOUT  duration = 3200 ms  (start 12050 -> end 15250 ms)
    min Vrms = 2.5 V (max sag 98.9 %)   Irms at detection = 1.71 A

>>> [t=    18140 ms] FAULT START #3  OVERCURRENT  (window 250 ms)
    Irms = 5.52 A (limit 5.00 A)   Vrms = 218.6 V
    abnormal since t=18120 ms, confirmed after 20 ms

[   19.0 s] Vrms= 216.9 V ( -1.4%) Irms= 7.90 A | win  250 ms | OVERCURRENT      | 100:OC 250:OC 500:OC 1000:OC | set 220 V 8.00 A

<<< [t=    21200 ms] FAULT END  OVERCURRENT  duration = 3080 ms  (start 18120 -> end 21200 ms)
    max Irms = 8.03 A

*** Active RMS window = 100 ms (drives LEDs and event log)

*** [NOISE] 30 ms voltage glitch injected

>>> [t=    92710 ms] FAULT START #4  VOLTAGE SAG  (window 100 ms)
    Vrms = 186.0 V (sag 15.4 %)   Irms = 1.69 A
    abnormal since t=92690 ms, confirmed after 20 ms

[   92.8 s] Vrms= 185.4 V (-15.7%) Irms= 1.71 A | win  100 ms | VOLTAGE SAG      | 100:SAG 250:OK 500:OK 1000:OK | set 220 V 2.00 A

<<< [t=    92780 ms] FAULT END  VOLTAGE SAG  duration = 90 ms  (start 92690 -> end 92780 ms)
    min Vrms = 185.3 V (max sag 15.8 %)   Irms at detection = 1.69 A

---------------------------- EVENT LOG ----------------------------
id,type,window_ms,start_ms,detect_ms,end_ms,duration_ms,vrms_detect_V,vrms_extreme_V,irms_detect_A,irms_max_A
1,VOLTAGE SAG,250,6150,6170,9190,3040,192.9,168.7,1.75,1.92
2,VOLTAGE DROPOUT,250,12050,12070,15250,3200,188.0,2.5,1.71,1.95
3,OVERCURRENT,250,18120,18140,21200,3080,218.6,221.0,5.52,8.03
4,VOLTAGE SAG,100,92690,92710,92780,90,186.0,185.3,1.69,2.03
Alarms per window since reset: 100ms=5 250ms=3 500ms=3 1000ms=3
-------------------------------------------------------------------
```

Notes on the output:
* The `Vrms` printed in `FAULT START` is the value at the moment of confirmation, while the RMS is still falling. The final level is shown in the status lines and as `min Vrms` at the end.
* "confirmed after 20 ms" = 3 evaluations, 10 ms apart.
* During the sag, the 1000 ms window still shows `SAG` while the 250 ms window already shows `DROP`: the longer window is slower to follow the change.

---

## Troubleshooting

| Problem | Solution |
|---|---|
| "Compilation error" | Make sure you pasted the **whole** `sketch.ino` (first line `/*`, last line `}`), and the board is ESP32. |
| Circuit is empty or tiny | Click the simulation area and press **F** (Fit). Check that `diagram.json` was pasted completely (valid JSON). |
| Vrms ≈ 0 and DROPOUT at start | Pot 1 is at zero. Turn it to about ¾ (set ≈ 220 V). |
| Typing in the Serial Monitor does nothing | Click the input line at the very bottom of the Serial Monitor, type a single letter and press Enter. |
| LEDs never light | Check the LED orientation (anode A to resistor, cathode C to GND) in `diagram.json`. |
| Simulation runs slowly | The speed indicator should be near 100 %. Close other browser tabs. The code samples at 1 kHz and is light enough for real-time simulation. |
