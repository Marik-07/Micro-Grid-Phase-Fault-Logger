/*
 * ============================================================================
 *  MICRO-GRID PHASE FAULT LOGGER
 *  Detect Voltage Sag and Phase Dropouts in AC Lines (single-phase prototype)
 * ============================================================================
 *  Student    : Abdullaev Mardonbek
 *  Group      : EEAIR-25
 *  Checked by : Mrs. Tauheed Khan
 * ----------------------------------------------------------------------------
 *  Board      : ESP32 DevKit V1 (Wokwi part: wokwi-esp32-devkit-v1)
 *  Sensors    : ZMPT101B (AC voltage) and ACS712-20A (AC current)
 *               -> in Wokwi they are replaced by two potentiometers.
 *  Outputs    : Green LED = normal, Red LED = fault, Serial Monitor log.
 *
 *  Research question:
 *    "What rolling RMS window size balances detection speed and false alarms
 *     during line noise?"
 *
 *  How the simulation works (SIMULATION_MODE = 1):
 *    A potentiometer gives a DC level, not an AC wave. So the ESP32 reads the
 *    two potentiometers as "set-points" (line voltage 0-300 V, load current
 *    0-10 A) and builds the AC waveform that the real sensor would output:
 *        ADC sample = 2048 + offset error + amplitude * sin(2*pi*50*t) + noise
 *    These synthetic ADC samples then go through EXACTLY the same processing
 *    chain as real sensor samples (offset removal -> rolling RMS -> fault
 *    detection -> logging). With SIMULATION_MODE = 0 the code reads the real
 *    ZMPT101B / ACS712 outputs on the same pins instead.
 *
 *  Four rolling RMS windows (100, 250, 500, 1000 ms) run IN PARALLEL on the
 *  same samples, so you can compare them live. The "active" window (selected
 *  with keys 1-4) drives the LEDs and the detailed event log.
 *
 *  SAFETY: This is a LOW-VOLTAGE EDUCATIONAL SIMULATION. Never connect AC
 *  mains voltage directly to the ESP32 or to a breadboard.
 *
 *  Serial commands (Serial Monitor, 115200 baud):
 *    h = help              1/2/3/4 = select 100/250/500/1000 ms window
 *    n = noise on/off      s = inject noise spike burst (15 ms)
 *    g = inject glitch     e = run rolling-RMS window experiment
 *    l = print event log   c = clear event log
 *    p = pause/resume status lines
 *  Push button (GPIO4) = inject a 30 ms voltage glitch (short line noise).
 * ============================================================================
 */

#include <Arduino.h>
#include <math.h>

// ============================================================================
// 1. OPERATING MODE
// ============================================================================
// 1 = Wokwi simulation (potentiometers set the line values, AC is synthesized)
// 0 = real hardware (ZMPT101B and ACS712 connected to the ADC pins)
#define SIMULATION_MODE 1

// ============================================================================
// 2. PIN ASSIGNMENT (must match diagram.json)
// ============================================================================
const uint8_t PIN_VOLTAGE_SENSOR = 34;  // ADC1_CH6, input-only pin  (pot 1 / ZMPT101B OUT)
const uint8_t PIN_CURRENT_SENSOR = 35;  // ADC1_CH7, input-only pin  (pot 2 / ACS712 OUT via divider)
const uint8_t PIN_LED_GREEN      = 18;  // Green LED (normal)  through 220 ohm resistor
const uint8_t PIN_LED_RED        = 19;  // Red LED   (fault)   through 220 ohm resistor
const uint8_t PIN_NOISE_BUTTON   = 4;   // Push button to GND (internal pull-up)

// ============================================================================
// 3. ELECTRICAL THRESHOLDS (configurable)
//    Typical values inspired by IEC 61000-4-30 / EN 50160 definitions.
//    Real thresholds depend on the electrical system and the standard used.
// ============================================================================
const float V_NOMINAL             = 220.0f;  // nominal line voltage (V RMS)
const float SAG_THRESHOLD_PCT     = 90.0f;   // sag if Vrms < 90 % of nominal
const float SAG_CLEAR_PCT         = 92.0f;   // sag ends when Vrms >= 92 % (hysteresis)
const float DROPOUT_THRESHOLD_PCT = 10.0f;   // dropout / interruption if Vrms < 10 %
const float SWELL_THRESHOLD_PCT   = 110.0f;  // swell (over-voltage) if Vrms > 110 %
const float SWELL_CLEAR_PCT       = 108.0f;  // swell ends when Vrms <= 108 %
const float OVERCURRENT_A         = 5.0f;    // over-current if Irms > 5.0 A
const float OVERCURRENT_CLEAR_A   = 4.5f;    // over-current ends when Irms <= 4.5 A

// Thresholds in volts (calculated once from the percentages above)
const float V_SAG       = V_NOMINAL * SAG_THRESHOLD_PCT / 100.0f;      // 198 V
const float V_SAG_CLEAR = V_NOMINAL * SAG_CLEAR_PCT / 100.0f;          // 202.4 V
const float V_DROPOUT   = V_NOMINAL * DROPOUT_THRESHOLD_PCT / 100.0f;  // 22 V
const float V_SWELL     = V_NOMINAL * SWELL_THRESHOLD_PCT / 100.0f;    // 242 V
const float V_SWELL_CLR = V_NOMINAL * SWELL_CLEAR_PCT / 100.0f;        // 237.6 V

// ============================================================================
// 4. SAMPLING AND ROLLING RMS SETTINGS
// ============================================================================
const uint32_t SAMPLE_RATE_HZ   = 1000;                      // 1 sample per ms (20 per 50 Hz cycle)
const uint32_t SAMPLE_PERIOD_US = 1000000UL / SAMPLE_RATE_HZ;
const uint8_t  NUM_WINDOWS      = 4;
const uint16_t WINDOW_MS[NUM_WINDOWS] = {100, 250, 500, 1000};  // windows to compare
const uint16_t RING_SIZE        = 1000;  // ring buffer length = largest window (samples)
const uint16_t EVAL_PERIOD_MS   = 10;    // RMS is evaluated every 10 ms (half a cycle)
const uint8_t  CONFIRM_EVALS    = 3;     // 3 abnormal evaluations in a row (first one + 20 ms) = confirmed
const uint8_t  CLEAR_EVALS      = 5;     // 5 normal evaluations in a row (first one + 40 ms) = cleared
const uint8_t  DEFAULT_WINDOW   = 1;     // index into WINDOW_MS (1 = 250 ms, chosen from experiment)

// ============================================================================
// 5. CALIBRATION
//    VOLTS_PER_COUNT: line volts represented by one ADC count after offset removal.
//    300 V RMS (424 V peak) -> 1800 counts peak  =>  424.26 / 1800 = 0.2357 V/count
//    AMPS_PER_COUNT : ACS712-20A = 100 mV/A, divided by 2/3 to fit 3.3 V
//                     => 66 mV/A at the ADC. 1 count = 3.3 V / 4095 = 0.806 mV
//                     => 0.806 / 66 = 0.0122 A/count
//    On real hardware these two numbers must be calibrated with a true-RMS meter.
// ============================================================================
const float VOLTS_PER_COUNT = 0.2357f;
const float AMPS_PER_COUNT  = 0.0122f;
const float ADC_MIDPOINT    = 2048.0f;        // ideal sensor offset (1.65 V)
const float DC_TRACK_ALPHA  = 1.0f / 1024.0f; // speed of automatic offset tracking (~1 s)

// ============================================================================
// 6. SIMULATION SETTINGS (used only when SIMULATION_MODE = 1 and in experiment)
// ============================================================================
const float SIM_V_FULL_SCALE      = 300.0f;  // pot 1 fully clockwise = 300 V RMS
const float SIM_I_FULL_SCALE      = 10.0f;   // pot 2 fully clockwise = 10 A RMS
const float SIM_LINE_FREQ_HZ      = 50.0f;   // simulated grid frequency
const float SIM_CURRENT_LAG_DEG   = 18.0f;   // current lags voltage (PF = cos 18 deg = 0.95)
const int   SIM_V_OFFSET_ERR      = 25;      // sensor offset error in counts (removed by software)
const int   SIM_I_OFFSET_ERR      = -15;
const float SIM_V_NOISE_COUNTS    = 12.0f;   // random measurement noise (1 sigma, counts)
const float SIM_I_NOISE_COUNTS    = 6.0f;
const float SIM_WANDER_LIMIT      = 0.015f;  // slow random voltage fluctuation, max +/-1.5 %
const bool  SIM_LOAD_FOLLOWS_VOLT = true;    // resistive load: current falls when voltage falls

// ============================================================================
// 7. OTHER SETTINGS
// ============================================================================
const uint32_t STATUS_PERIOD_MS = 1000;  // status line period
const uint16_t LOG_SIZE         = 40;    // number of finished events kept in RAM
const uint16_t MAX_CATCHUP      = 100;   // max samples processed in one loop() pass

// ============================================================================
// 8. DATA TYPES
// ============================================================================
enum FaultType : uint8_t {
  FAULT_NONE = 0,
  FAULT_SAG,          // voltage below sag threshold
  FAULT_DROPOUT,      // voltage close to zero (loss of voltage / simulated phase loss)
  FAULT_SWELL,        // voltage above swell threshold
  FAULT_OVERCURRENT   // current above current threshold
};

enum EventPhase : uint8_t { PH_START = 0, PH_UPGRADE, PH_END };
enum Source : uint8_t { SRC_LIVE = 0, SRC_EXPERIMENT };

// One logged fault event
struct FaultEvent {
  uint16_t  id;
  FaultType type;
  uint8_t   window;        // index of the RMS window that detected it
  uint32_t  startMs;       // first abnormal RMS evaluation (fault start time)
  uint32_t  detectMs;      // time the fault was confirmed
  uint32_t  upgradeMs;     // time a SAG became a DROPOUT (0 = never)
  uint32_t  endMs;         // fault end time
  float     vrmsAtDetect;
  float     irmsAtDetect;
  float     vrmsExtreme;   // min Vrms (sag/dropout) or max Vrms (swell)
  float     irmsMax;
};

// Forward declaration (implemented further below). Declared here so the
// Arduino pre-processor does not need to generate a prototype for it.
void reportFault(uint8_t source, const FaultEvent &ev, uint8_t phase);

// ----------------------------------------------------------------------------
// Detector: a small state machine for one measurement channel.
//   IDLE -> (abnormal for CONFIRM_EVALS evaluations) -> ACTIVE
//   ACTIVE -> (normal for CLEAR_EVALS evaluations)   -> IDLE  (event logged)
// ----------------------------------------------------------------------------
struct Detector {
  bool      active;
  FaultEvent ev;
  uint8_t   pendingCount;    // consecutive abnormal evaluations while idle
  uint8_t   pendingFamily;   // 1 = low voltage, 2 = high voltage, 3 = current
  uint32_t  pendingSinceMs;
  uint8_t   upgradeCount;    // consecutive DROPOUT evaluations during a SAG
  uint8_t   clearCount;      // consecutive normal evaluations while active
  uint32_t  clearSinceMs;

  void reset() {
    active = false; pendingCount = 0; pendingFamily = 0; pendingSinceMs = 0;
    upgradeCount = 0; clearCount = 0; clearSinceMs = 0;
    memset(&ev, 0, sizeof(ev));
  }

  static FaultType classifyVoltage(float v) {
    if (v < V_DROPOUT) return FAULT_DROPOUT;
    if (v < V_SAG)     return FAULT_SAG;
    if (v > V_SWELL)   return FAULT_SWELL;
    return FAULT_NONE;
  }
  static uint8_t family(FaultType t) {
    if (t == FAULT_SAG || t == FAULT_DROPOUT) return 1;
    if (t == FAULT_SWELL) return 2;
    if (t == FAULT_OVERCURRENT) return 3;
    return 0;
  }

  // Common "start a new event" code
  void startEvent(uint8_t src, uint8_t win, FaultType t, uint32_t now, float v, float i, uint16_t id) {
    active = true;
    memset(&ev, 0, sizeof(ev));
    ev.id = id; ev.type = t; ev.window = win;
    ev.startMs = pendingSinceMs; ev.detectMs = now;
    ev.vrmsAtDetect = v; ev.irmsAtDetect = i;
    ev.vrmsExtreme = v; ev.irmsMax = i;
    upgradeCount = 0; clearCount = 0;
    reportFault(src, ev, PH_START);
  }

  // Common "normal again?" code
  void checkClear(uint8_t src, bool normalNow, uint32_t now) {
    if (normalNow) {
      if (clearCount == 0) clearSinceMs = now;
      if (++clearCount >= CLEAR_EVALS) {
        ev.endMs = clearSinceMs;          // fault ended at first normal evaluation
        active = false;
        clearCount = 0; pendingCount = 0;
        reportFault(src, ev, PH_END);
      }
    } else {
      clearCount = 0;
    }
  }

  // Voltage channel: SAG, DROPOUT, SWELL
  void updateVoltage(uint8_t src, uint8_t win, uint32_t now, float v, float i, uint16_t &idCounter) {
    FaultType c = classifyVoltage(v);
    if (!active) {
      if (c == FAULT_NONE) { pendingCount = 0; return; }
      if (pendingCount == 0 || family(c) != pendingFamily) {
        pendingCount = 0; pendingSinceMs = now; pendingFamily = family(c);
      }
      if (++pendingCount >= CONFIRM_EVALS) startEvent(src, win, c, now, v, i, ++idCounter);
      return;
    }
    // ---- event is active: track the worst values ----
    if (i > ev.irmsMax) ev.irmsMax = i;
    bool lowFamily = (ev.type == FAULT_SAG || ev.type == FAULT_DROPOUT);
    if (lowFamily && v < ev.vrmsExtreme) ev.vrmsExtreme = v;
    if (!lowFamily && v > ev.vrmsExtreme) ev.vrmsExtreme = v;
    // ---- a SAG can become a DROPOUT if the voltage keeps falling ----
    if (ev.type == FAULT_SAG && c == FAULT_DROPOUT) {
      if (++upgradeCount >= CONFIRM_EVALS) {
        ev.type = FAULT_DROPOUT; ev.upgradeMs = now;
        reportFault(src, ev, PH_UPGRADE);
      }
    } else {
      upgradeCount = 0;
    }
    // ---- end of event (with hysteresis) ----
    bool normalNow = lowFamily ? (v >= V_SAG_CLEAR) : (v <= V_SWELL_CLR);
    checkClear(src, normalNow, now);
  }

  // Current channel: OVERCURRENT
  void updateCurrent(uint8_t src, uint8_t win, uint32_t now, float v, float i, uint16_t &idCounter) {
    if (!active) {
      if (i <= OVERCURRENT_A) { pendingCount = 0; return; }
      if (pendingCount == 0) { pendingSinceMs = now; pendingFamily = 3; }
      if (++pendingCount >= CONFIRM_EVALS) startEvent(src, win, FAULT_OVERCURRENT, now, v, i, ++idCounter);
      return;
    }
    if (i > ev.irmsMax) ev.irmsMax = i;
    ev.vrmsExtreme = v;
    checkClear(src, i <= OVERCURRENT_CLEAR_A, now);
  }
};

// ----------------------------------------------------------------------------
// One rolling RMS window: running sums of squared samples + its detectors
// ----------------------------------------------------------------------------
struct RmsWindow {
  uint16_t n;        // window length in samples (= ms at 1 kHz)
  int64_t  sumV2;    // sum of v^2 over the last n samples (exact integer math)
  int64_t  sumI2;    // sum of i^2 over the last n samples
  float    vrms;     // latest voltage RMS (V)
  float    irms;     // latest current RMS (A)
  Detector vDet;     // voltage fault detector
  Detector iDet;     // current fault detector
};

// ----------------------------------------------------------------------------
// Analyzer: offset removal + ring buffer + 4 rolling RMS windows
// ----------------------------------------------------------------------------
struct Analyzer {
  uint8_t   source;               // SRC_LIVE or SRC_EXPERIMENT
  int16_t   vRing[RING_SIZE];     // last 1000 offset-free voltage samples (counts)
  int16_t   iRing[RING_SIZE];     // last 1000 offset-free current samples (counts)
  uint16_t  head;                 // next write position in the ring
  uint32_t  samplesSeen;
  float     dcV, dcI;             // estimated sensor offsets (counts)
  uint32_t  nowMs;                // sample clock (1 sample = 1 ms)
  uint16_t  idCounter;
  RmsWindow w[NUM_WINDOWS];

  void reset(uint8_t src, uint32_t startMs) {
    source = src;
    memset(vRing, 0, sizeof(vRing));
    memset(iRing, 0, sizeof(iRing));
    head = 0; samplesSeen = 0; idCounter = 0;
    dcV = ADC_MIDPOINT; dcI = ADC_MIDPOINT;
    nowMs = startMs;
    for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
      w[k].n = (uint16_t)((uint32_t)WINDOW_MS[k] * SAMPLE_RATE_HZ / 1000UL);
      w[k].sumV2 = 0; w[k].sumI2 = 0; w[k].vrms = 0; w[k].irms = 0;
      w[k].vDet.reset(); w[k].iDet.reset();
    }
  }

  // Add one raw ADC sample pair (0..4095) to the analyzer
  void addRawSample(int rawV, int rawI) {
    nowMs++;

    // ---- Step 1: remove the DC offset (sensor bias around 1.65 V) ----
    // The offset is tracked slowly with an exponential moving average, so the
    // 50 Hz signal itself is not removed, only the constant bias.
    dcV += ((float)rawV - dcV) * DC_TRACK_ALPHA;
    dcI += ((float)rawI - dcI) * DC_TRACK_ALPHA;
    int16_t v = (int16_t)lroundf((float)rawV - dcV);   // AC part only (counts)
    int16_t i = (int16_t)lroundf((float)rawI - dcI);

    // ---- Step 2: rolling sums. Remove the oldest sample of every window ----
    for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
      if (samplesSeen >= w[k].n) {
        uint16_t idx = (uint16_t)((head + RING_SIZE - w[k].n) % RING_SIZE);
        int32_t ov = vRing[idx], oi = iRing[idx];
        w[k].sumV2 -= ov * ov;
        w[k].sumI2 -= oi * oi;
      }
    }
    // ---- Step 3: store the new sample and add its square to every window ----
    vRing[head] = v; iRing[head] = i;
    head = (uint16_t)((head + 1) % RING_SIZE);
    for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
      w[k].sumV2 += (int32_t)v * v;
      w[k].sumI2 += (int32_t)i * i;
    }
    samplesSeen++;

    // ---- Step 4: every 10 ms compute RMS and run the fault detectors ----
    if (nowMs % EVAL_PERIOD_MS == 0) evaluate();
  }

  void evaluate() {
    for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
      uint32_t cnt = (samplesSeen < w[k].n) ? samplesSeen : w[k].n;
      if (cnt == 0) continue;
      // RMS = sqrt( (x1^2 + x2^2 + ... + xN^2) / N ), then convert counts -> V / A
      w[k].vrms = sqrtf((float)w[k].sumV2 / (float)cnt) * VOLTS_PER_COUNT;
      w[k].irms = sqrtf((float)w[k].sumI2 / (float)cnt) * AMPS_PER_COUNT;
      w[k].vDet.updateVoltage(source, k, nowMs, w[k].vrms, w[k].irms, idCounter);
      w[k].iDet.updateCurrent(source, k, nowMs, w[k].vrms, w[k].irms, idCounter);
    }
  }
};

// ----------------------------------------------------------------------------
// LineSimulator: produces the ADC samples that a ZMPT101B and an ACS712 would
// produce for a 50 Hz line. Used in SIMULATION_MODE and in the experiment.
// ----------------------------------------------------------------------------
const float SQRT2 = 1.41421356f;
float sineTable[256];             // one sine period, 256 points (filled in setup)

struct LineSimulator {
  uint32_t rng;                   // xorshift32 random generator state
  uint32_t phase, phaseInc, lag;  // phase accumulator (DDS) for a 50 Hz sine
  float    targetVrms;            // "true" line voltage (V RMS)
  float    targetIrms;            // "true" load current at nominal voltage (A RMS)
  float    wander;                // slow random fluctuation (-1.5 % .. +1.5 %)
  bool     noiseEnabled;
  uint16_t notchRemaining;        // ms left of a short glitch (voltage notch)
  float    notchDepth;            // 0 = full drop to zero, 0.5 = 50 % amplitude
  uint16_t spikeRemaining;        // ms left of an impulsive spike burst

  void begin(uint32_t seed) {
    rng = seed ? seed : 1;
    phase = 0;
    phaseInc = (uint32_t)(SIM_LINE_FREQ_HZ / SAMPLE_RATE_HZ * 4294967296.0);
    lag = (uint32_t)(SIM_CURRENT_LAG_DEG / 360.0 * 4294967296.0);
    targetVrms = V_NOMINAL; targetIrms = 2.0f; wander = 0;
    noiseEnabled = true; notchRemaining = 0; notchDepth = 0; spikeRemaining = 0;
  }
  uint32_t nextRand() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
  float rand01() { return (nextRand() >> 8) * (1.0f / 16777216.0f); }
  // Approximately Gaussian random number (mean 0, sigma 1), sum of 4 uniforms
  float gauss() { return (rand01() + rand01() + rand01() + rand01() - 2.0f) * 1.7320508f; }

  void nextSample(int &rawV, int &rawI) {
    float s  = sineTable[phase >> 24];
    float sI = sineTable[(phase - lag) >> 24];
    phase += phaseInc;

    // Slow random fluctuation of the line (small random measurement fluctuations)
    float lineFactor = 1.0f;
    if (noiseEnabled) {
      wander = wander * 0.9995f + 0.0004f * gauss();
      if (wander >  SIM_WANDER_LIMIT) wander =  SIM_WANDER_LIMIT;
      if (wander < -SIM_WANDER_LIMIT) wander = -SIM_WANDER_LIMIT;
      lineFactor += wander;
    }
    // Short glitch / notch (line noise, e.g. switching transient)
    if (notchRemaining > 0) { lineFactor *= notchDepth; notchRemaining--; }

    float vLine = targetVrms * lineFactor;                     // actual line RMS now
    float iLoad = targetIrms;
    if (SIM_LOAD_FOLLOWS_VOLT) iLoad *= vLine / V_NOMINAL;     // resistive load model

    float vAmpCounts = vLine * SQRT2 / VOLTS_PER_COUNT;        // peak in ADC counts
    float iAmpCounts = iLoad * SQRT2 / AMPS_PER_COUNT;
    float vInst = vAmpCounts * s;
    float iInst = iAmpCounts * sI;

    if (noiseEnabled) {
      vInst += SIM_V_NOISE_COUNTS * gauss();
      iInst += SIM_I_NOISE_COUNTS * gauss();
    }
    // Impulsive noise spike: +/- 1.0 .. 2.0 x nominal peak, random sign each ms
    if (spikeRemaining > 0) {
      float nominalPeak = V_NOMINAL * SQRT2 / VOLTS_PER_COUNT;
      float mag = nominalPeak * (1.0f + rand01());
      vInst += (rand01() < 0.5f) ? -mag : mag;
      spikeRemaining--;
    }
    rawV = (int)lroundf(ADC_MIDPOINT + SIM_V_OFFSET_ERR + vInst);
    rawI = (int)lroundf(ADC_MIDPOINT + SIM_I_OFFSET_ERR + iInst);
    // The ADC cannot read outside 0..4095 (0..3.3 V): clip like a real ADC
    rawV = constrain(rawV, 0, 4095);
    rawI = constrain(rawI, 0, 4095);
  }
};

// ----------------------------------------------------------------------------
// Experiment data types
// ----------------------------------------------------------------------------
enum TruthKind : uint8_t { K_SPIKE = 0, K_NOTCH, K_SAG_LONG, K_SAG_SHORT, K_DROP_LONG, K_DROP_SHORT, K_OC };

struct TruthEvent {          // an event injected by the experiment script
  uint8_t  kind;
  uint32_t onset;            // ms
  uint16_t dur;              // ms
  float    level;            // V (sag/dropout), A (overcurrent), depth (notch)
};

struct ExpRecord {           // an alarm raised by one of the windows
  uint8_t   win;
  FaultType type;            // final type (after possible upgrade)
  uint32_t  startMs, detectMs, upgradeMs, endMs;
};

const uint16_t MAX_TRUTH   = 120;
const uint16_t MAX_RECORDS = 400;

// ============================================================================
// 9. GLOBAL VARIABLES
// ============================================================================
Analyzer      liveAn;              // live measurement chain
LineSimulator liveSim;             // live waveform simulator (SIMULATION_MODE)
Analyzer      expAn;               // separate chain used by the experiment
LineSimulator expSim;

uint8_t   activeWindow = DEFAULT_WINDOW;
uint32_t  nextSampleUs = 0;
uint32_t  lastStatusMs = 0;
uint32_t  lastPotMs = 0;
uint32_t  overruns = 0;
bool      statusPaused = false;
float     potVolts = V_NOMINAL, potAmps = 2.0f;   // smoothed pot set-points
uint32_t  liveAlarmCount[NUM_WINDOWS] = {0, 0, 0, 0};

FaultEvent eventLog[LOG_SIZE];     // finished events (active window only)
uint16_t   logCount = 0;           // total finished events since last clear
uint16_t   liveEventId = 0;

bool      lastButton = true;
uint32_t  lastButtonMs = 0;

TruthEvent truth[MAX_TRUTH];
uint16_t   truthCount = 0;
ExpRecord  records[MAX_RECORDS];
uint16_t   recordCount = 0;

// Explicit prototypes (helps the Arduino pre-processor)
const char *faultName(FaultType t);
const char *shortState(uint8_t k);
void printHelp();
void printEventLog();
void printStatus();
void updateLeds();
void handleSerial();
void handleButton();
void readPotentiometers();
void processOneSample();
void runExperiment();

// ============================================================================
// 10. HELPER FUNCTIONS
// ============================================================================
const char *faultName(FaultType t) {
  switch (t) {
    case FAULT_SAG:         return "VOLTAGE SAG";
    case FAULT_DROPOUT:     return "VOLTAGE DROPOUT";
    case FAULT_SWELL:       return "VOLTAGE SWELL";
    case FAULT_OVERCURRENT: return "OVERCURRENT";
    default:                return "NORMAL";
  }
}

// Short state text of one window, e.g. "OK", "SAG", "DROP+OC"
const char *shortState(uint8_t k) {
  static char buf[16];
  const Detector &vd = liveAn.w[k].vDet;
  const Detector &id = liveAn.w[k].iDet;
  const char *vs = "";
  if (vd.active) vs = (vd.ev.type == FAULT_SAG) ? "SAG" : (vd.ev.type == FAULT_DROPOUT) ? "DROP" : "SWELL";
  if (!vd.active && !id.active) {
    if (vd.pendingCount > 0 || id.pendingCount > 0) return "wait";
    return "OK";
  }
  if (vd.active && id.active) { snprintf(buf, sizeof(buf), "%s+OC", vs); return buf; }
  if (id.active) return "OC";
  return vs;
}

// Fault sag/deviation helpers (see mathematical_analysis.md)
float sagPercent(float v)      { return (V_NOMINAL - v) / V_NOMINAL * 100.0f; }
float deviationPercent(float v){ return (v - V_NOMINAL) / V_NOMINAL * 100.0f; }

// ----------------------------------------------------------------------------
// reportFault(): called by the detectors when an event starts, is upgraded
// (SAG -> DROPOUT) or ends.
// ----------------------------------------------------------------------------
void reportFault(uint8_t source, const FaultEvent &ev, uint8_t phase) {
  // ---------- experiment mode: just store the alarm ----------
  if (source == SRC_EXPERIMENT) {
    if (phase == PH_START) {
      if (recordCount < MAX_RECORDS) {
        ExpRecord &r = records[recordCount++];
        r.win = ev.window; r.type = ev.type;
        r.startMs = ev.startMs; r.detectMs = ev.detectMs; r.upgradeMs = 0; r.endMs = 0;
      }
    } else {
      // find the open record of this window (search backwards)
      for (int j = (int)recordCount - 1; j >= 0; j--) {
        if (records[j].win == ev.window && records[j].startMs == ev.startMs) {
          records[j].type = ev.type;
          if (phase == PH_UPGRADE) records[j].upgradeMs = ev.upgradeMs;
          if (phase == PH_END) records[j].endMs = ev.endMs;
          break;
        }
      }
    }
    return;
  }

  // ---------- live mode ----------
  if (phase == PH_START) liveAlarmCount[ev.window]++;
  if (ev.window != activeWindow) return;   // only the active window is printed/logged

  if (phase == PH_START) {
    liveEventId++;
    Serial.printf("\n>>> [t=%9lu ms] FAULT START #%u  %s  (window %u ms)\n",
                  (unsigned long)ev.detectMs, liveEventId, faultName(ev.type), WINDOW_MS[ev.window]);
    if (ev.type == FAULT_OVERCURRENT)
      Serial.printf("    Irms = %.2f A (limit %.2f A)   Vrms = %.1f V\n",
                    ev.irmsAtDetect, OVERCURRENT_A, ev.vrmsAtDetect);
    else if (ev.type == FAULT_SWELL)
      Serial.printf("    Vrms = %.1f V (deviation %+.1f %%)   Irms = %.2f A\n",
                    ev.vrmsAtDetect, deviationPercent(ev.vrmsAtDetect), ev.irmsAtDetect);
    else
      Serial.printf("    Vrms = %.1f V (sag %.1f %%)   Irms = %.2f A\n",
                    ev.vrmsAtDetect, sagPercent(ev.vrmsAtDetect), ev.irmsAtDetect);
    Serial.printf("    abnormal since t=%lu ms, confirmed after %lu ms\n\n",
                  (unsigned long)ev.startMs, (unsigned long)(ev.detectMs - ev.startMs));
  } else if (phase == PH_UPGRADE) {
    Serial.printf("\n>>> [t=%9lu ms] FAULT UPGRADE  VOLTAGE SAG -> VOLTAGE DROPOUT  (Vrms = %.1f V)\n\n",
                  (unsigned long)ev.upgradeMs, ev.vrmsExtreme);
  } else {  // PH_END
    uint32_t dur = ev.endMs - ev.startMs;   // Fault Duration = End Time - Start Time
    Serial.printf("\n<<< [t=%9lu ms] FAULT END  %s  duration = %lu ms  (start %lu -> end %lu ms)\n",
                  (unsigned long)ev.endMs, faultName(ev.type), (unsigned long)dur,
                  (unsigned long)ev.startMs, (unsigned long)ev.endMs);
    if (ev.type == FAULT_OVERCURRENT)
      Serial.printf("    max Irms = %.2f A\n\n", ev.irmsMax);
    else if (ev.type == FAULT_SWELL)
      Serial.printf("    max Vrms = %.1f V   max Irms = %.2f A\n\n", ev.vrmsExtreme, ev.irmsMax);
    else
      Serial.printf("    min Vrms = %.1f V (max sag %.1f %%)   Irms at detection = %.2f A\n\n",
                    ev.vrmsExtreme, sagPercent(ev.vrmsExtreme), ev.irmsAtDetect);
    // store in the circular event log
    eventLog[logCount % LOG_SIZE] = ev;
    eventLog[logCount % LOG_SIZE].id = liveEventId;
    logCount++;
  }
}

// ============================================================================
// 11. SERIAL OUTPUT
// ============================================================================
void printHelp() {
  Serial.println(F("\n================ MICRO-GRID PHASE FAULT LOGGER ================"));
  Serial.printf("Mode: %s | Nominal %.0f V | Sag < %.0f V | Dropout < %.0f V | Swell > %.0f V | OC > %.1f A\n",
                SIMULATION_MODE ? "SIMULATION (potentiometers)" : "REAL SENSORS",
                V_NOMINAL, V_SAG, V_DROPOUT, V_SWELL, OVERCURRENT_A);
  Serial.printf("Sampling %lu Hz | RMS evaluated every %u ms | confirm: %u evaluations (%u ms) | clear: %u evaluations (%u ms)\n",
                (unsigned long)SAMPLE_RATE_HZ, EVAL_PERIOD_MS,
                CONFIRM_EVALS, (CONFIRM_EVALS - 1) * EVAL_PERIOD_MS,
                CLEAR_EVALS, (CLEAR_EVALS - 1) * EVAL_PERIOD_MS);
  Serial.println(F("Commands: 1/2/3/4 = window 100/250/500/1000 ms | n = noise on/off"));
  Serial.println(F("          s = spike burst | g = 30 ms glitch | e = run window experiment"));
  Serial.println(F("          l = event log  | c = clear log | p = pause status | h = help"));
  Serial.println(F("Button (GPIO4) = 30 ms glitch. Pot 1 = line voltage, Pot 2 = load current."));
  Serial.printf("Active window: %u ms\n", WINDOW_MS[activeWindow]);
  Serial.println(F("===============================================================\n"));
}

void printEventLog() {
  Serial.println(F("\n---------------------------- EVENT LOG ----------------------------"));
  Serial.println(F("id,type,window_ms,start_ms,detect_ms,end_ms,duration_ms,vrms_detect_V,vrms_extreme_V,irms_detect_A,irms_max_A"));
  uint16_t n = (logCount < LOG_SIZE) ? logCount : LOG_SIZE;
  uint16_t first = (logCount < LOG_SIZE) ? 0 : (logCount % LOG_SIZE);
  for (uint16_t j = 0; j < n; j++) {
    const FaultEvent &e = eventLog[(first + j) % LOG_SIZE];
    Serial.printf("%u,%s,%u,%lu,%lu,%lu,%lu,%.1f,%.1f,%.2f,%.2f\n",
                  e.id, faultName(e.type), WINDOW_MS[e.window],
                  (unsigned long)e.startMs, (unsigned long)e.detectMs, (unsigned long)e.endMs,
                  (unsigned long)(e.endMs - e.startMs),
                  e.vrmsAtDetect, e.vrmsExtreme, e.irmsAtDetect, e.irmsMax);
  }
  if (n == 0) Serial.println(F("(no finished events yet)"));
  const RmsWindow &aw = liveAn.w[activeWindow];
  if (aw.vDet.active) Serial.printf("ACTIVE NOW: %s since t=%lu ms\n", faultName(aw.vDet.ev.type), (unsigned long)aw.vDet.ev.startMs);
  if (aw.iDet.active) Serial.printf("ACTIVE NOW: OVERCURRENT since t=%lu ms\n", (unsigned long)aw.iDet.ev.startMs);
  Serial.printf("Alarms per window since reset: 100ms=%lu 250ms=%lu 500ms=%lu 1000ms=%lu\n",
                (unsigned long)liveAlarmCount[0], (unsigned long)liveAlarmCount[1],
                (unsigned long)liveAlarmCount[2], (unsigned long)liveAlarmCount[3]);
  Serial.println(F("-------------------------------------------------------------------\n"));
}

void printStatus() {
  const RmsWindow &aw = liveAn.w[activeWindow];
  const char *status = "NORMAL";
  static char buf[40];
  if (aw.vDet.active && aw.iDet.active) {
    snprintf(buf, sizeof(buf), "%s + OVERCURRENT", faultName(aw.vDet.ev.type)); status = buf;
  } else if (aw.vDet.active) status = faultName(aw.vDet.ev.type);
  else if (aw.iDet.active)   status = "OVERCURRENT";
  else if (aw.vDet.pendingCount || aw.iDet.pendingCount) status = "CHECKING";

  Serial.printf("[%7.1f s] Vrms=%6.1f V (%+5.1f%%) Irms=%5.2f A | win %4u ms | %-16s | 100:%s 250:%s 500:%s 1000:%s",
                liveAn.nowMs / 1000.0f, aw.vrms, deviationPercent(aw.vrms), aw.irms,
                WINDOW_MS[activeWindow], status,
                shortState(0), shortState(1), shortState(2), shortState(3));
#if SIMULATION_MODE
  Serial.printf(" | set %.0f V %.2f A%s", potVolts, potAmps, liveSim.noiseEnabled ? "" : " noise OFF");
#endif
  Serial.println();
}

// ============================================================================
// 12. LED INDICATION
//   NORMAL   : green ON,  red OFF
//   CHECKING : green blinking (abnormal value, not yet confirmed)
//   FAULT    : green OFF, red ON  (DROPOUT: red blinking fast)
// ============================================================================
void updateLeds() {
  const RmsWindow &aw = liveAn.w[activeWindow];
  bool fault   = aw.vDet.active || aw.iDet.active;
  bool pending = aw.vDet.pendingCount > 0 || aw.iDet.pendingCount > 0;
  bool dropout = aw.vDet.active && aw.vDet.ev.type == FAULT_DROPOUT;
  uint32_t t = millis();
  if (fault) {
    digitalWrite(PIN_LED_GREEN, LOW);
    digitalWrite(PIN_LED_RED, dropout ? ((t / 125) % 2) : HIGH);
  } else {
    digitalWrite(PIN_LED_RED, LOW);
    digitalWrite(PIN_LED_GREEN, pending ? ((t / 100) % 2) : HIGH);
  }
}

// ============================================================================
// 13. INPUTS: serial commands, push button, potentiometers
// ============================================================================
void handleSerial() {
  while (Serial.available()) {
    char ch = (char)Serial.read();
    switch (ch) {
      case '1': case '2': case '3': case '4':
        activeWindow = (uint8_t)(ch - '1');
        Serial.printf("\n*** Active RMS window = %u ms (drives LEDs and event log)\n\n", WINDOW_MS[activeWindow]);
        break;
      case 'n': case 'N':
        liveSim.noiseEnabled = !liveSim.noiseEnabled;
        Serial.printf("\n*** Background noise %s\n\n", liveSim.noiseEnabled ? "ON" : "OFF");
        break;
      case 's': case 'S':
        liveSim.spikeRemaining = 15;
        Serial.println(F("\n*** [NOISE] 15 ms spike burst injected\n"));
        break;
      case 'g': case 'G':
        liveSim.notchRemaining = 30; liveSim.notchDepth = 0.0f;
        Serial.println(F("\n*** [NOISE] 30 ms voltage glitch injected\n"));
        break;
      case 'e': case 'E': runExperiment(); break;
      case 'l': case 'L': printEventLog(); break;
      case 'c': case 'C':
        logCount = 0; for (uint8_t k = 0; k < NUM_WINDOWS; k++) liveAlarmCount[k] = 0;
        Serial.println(F("\n*** Event log cleared\n"));
        break;
      case 'p': case 'P':
        statusPaused = !statusPaused;
        Serial.printf("\n*** Status lines %s\n\n", statusPaused ? "PAUSED" : "RESUMED");
        break;
      case 'h': case 'H': case '?': printHelp(); break;
      default: break;  // ignore CR, LF and unknown keys
    }
  }
}

void handleButton() {
  bool b = digitalRead(PIN_NOISE_BUTTON);          // HIGH = released (pull-up)
  uint32_t t = millis();
  if (lastButton && !b && (t - lastButtonMs) > 200) {   // falling edge + debounce
    lastButtonMs = t;
#if SIMULATION_MODE
    liveSim.notchRemaining = 30; liveSim.notchDepth = 0.0f;
    Serial.println(F("\n*** [BUTTON] 30 ms voltage glitch injected (short line noise)\n"));
#else
    Serial.println(F("\n*** [BUTTON] noise injection is only available in SIMULATION_MODE\n"));
#endif
  }
  lastButton = b;
}

// Read both potentiometers (simulation set-points), smoothed
void readPotentiometers() {
  int pv = analogRead(PIN_VOLTAGE_SENSOR);
  int pi = analogRead(PIN_CURRENT_SENSOR);
  float v = pv / 4095.0f * SIM_V_FULL_SCALE;
  float a = pi / 4095.0f * SIM_I_FULL_SCALE;
  potVolts += (v - potVolts) * 0.5f;
  potAmps  += (a - potAmps)  * 0.5f;
  if (fabsf(v - potVolts) < 0.05f) potVolts = v;
  if (fabsf(a - potAmps)  < 0.001f) potAmps = a;
  liveSim.targetVrms = potVolts;
  liveSim.targetIrms = potAmps;
}

// Acquire one sample pair (real or simulated) and give it to the analyzer
void processOneSample() {
  int rawV, rawI;
#if SIMULATION_MODE
  liveSim.nextSample(rawV, rawI);
#else
  rawV = analogRead(PIN_VOLTAGE_SENSOR);
  rawI = analogRead(PIN_CURRENT_SENSOR);
#endif
  liveAn.addRawSample(rawV, rawI);
}

// ============================================================================
// 14. ROLLING RMS WINDOW EXPERIMENT
//   Runs a fixed, repeatable test script through all four windows at once,
//   using simulated time (no waiting). Results are SIMULATION results.
// ============================================================================
void addTruth(uint8_t kind, uint32_t onset, uint16_t dur, float level) {
  if (truthCount < MAX_TRUTH) {
    truth[truthCount].kind = kind; truth[truthCount].onset = onset;
    truth[truthCount].dur = dur;   truth[truthCount].level = level;
    truthCount++;
  }
}

void runExperiment() {
  const uint32_t WARMUP = 3000;
  LineSimulator sched; sched.begin(777);           // random generator for the script
  truthCount = 0; recordCount = 0;

  // ---------- Build the test script ----------
  uint32_t phaseA = WARMUP;            // A: normal line + small random fluctuations (20 s)
  uint32_t phaseB = phaseA + 20000;    // B: 20 impulsive spike bursts (5..15 ms, like EFT bursts)
  uint32_t t = phaseB;
  for (int j = 0; j < 20; j++) { t += 800 + (sched.nextRand() % 400); addTruth(K_SPIKE, t, 5 + sched.nextRand() % 11, 0); }
  uint32_t phaseC = t + 1500;          // C: 20 short notches (10..30 ms, depth 0..50 %)
  t = phaseC;
  for (int j = 0; j < 20; j++) { t += 1200 + (sched.nextRand() % 400); addTruth(K_NOTCH, t, 10 + sched.nextRand() % 21, 0.5f * sched.rand01()); }
  uint32_t phaseD = t + 2500;          // D..H: real faults, 5 trials each
  t = phaseD;
  for (int j = 0; j < 5; j++) { t += 2500 + sched.nextRand() % 20; addTruth(K_SAG_LONG,   t, 2000, 170.0f); t += 2000; }
  for (int j = 0; j < 5; j++) { t += 2500 + sched.nextRand() % 20; addTruth(K_SAG_SHORT,  t, 150,  160.0f); t += 150;  }
  for (int j = 0; j < 5; j++) { t += 2500 + sched.nextRand() % 20; addTruth(K_DROP_LONG,  t, 2000, 0.0f);   t += 2000; }
  for (int j = 0; j < 5; j++) { t += 2500 + sched.nextRand() % 20; addTruth(K_DROP_SHORT, t, 200,  0.0f);   t += 200;  }
  for (int j = 0; j < 5; j++) { t += 2500 + sched.nextRand() % 20; addTruth(K_OC,         t, 2000, 8.0f);   t += 2000; }
  uint32_t endT = t + 3000;

  Serial.println(F("\n=================== ROLLING RMS WINDOW EXPERIMENT ==================="));
  Serial.printf("Simulating %.1f s of line data through 4 windows (this is NOT a hardware measurement)...\n", endT / 1000.0f);

  // ---------- Run the simulation ----------
  expSim.begin(20261204);
  expSim.targetVrms = V_NOMINAL; expSim.targetIrms = 2.0f;
  expAn.reset(SRC_EXPERIMENT, 0);

  // stability statistics during phase A (Welford mean / variance)
  double mean[NUM_WINDOWS] = {0}, m2[NUM_WINDOWS] = {0};
  float vmin[NUM_WINDOWS], vmax[NUM_WINDOWS];
  uint32_t nStat = 0;
  for (uint8_t k = 0; k < NUM_WINDOWS; k++) { vmin[k] = 1e9f; vmax[k] = -1e9f; }

  uint16_t nextTruth = 0;
  uint32_t levelEnd = 0; bool levelActive = false;
  for (uint32_t ms = 1; ms <= endT; ms++) {
    // apply injected events at their onset time
    while (nextTruth < truthCount && truth[nextTruth].onset == ms) {
      const TruthEvent &e = truth[nextTruth];
      switch (e.kind) {
        case K_SPIKE: expSim.spikeRemaining = e.dur; break;
        case K_NOTCH: expSim.notchRemaining = e.dur; expSim.notchDepth = e.level; break;
        case K_OC:    expSim.targetIrms = e.level; levelEnd = ms + e.dur; levelActive = true; break;
        default:      expSim.targetVrms = e.level; levelEnd = ms + e.dur; levelActive = true; break;
      }
      nextTruth++;
    }
    if (levelActive && ms == levelEnd) {      // end of a sag / dropout / overcurrent
      expSim.targetVrms = V_NOMINAL; expSim.targetIrms = 2.0f; levelActive = false;
    }
    int rv, ri;
    expSim.nextSample(rv, ri);
    expAn.addRawSample(rv, ri);

    // collect stability statistics in phase A
    if (ms > phaseA && ms < phaseB && (ms % EVAL_PERIOD_MS) == 0) {
      nStat++;
      for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
        float v = expAn.w[k].vrms;
        double d = v - mean[k]; mean[k] += d / nStat; m2[k] += d * (v - mean[k]);
        if (v < vmin[k]) vmin[k] = v;
        if (v > vmax[k]) vmax[k] = v;
      }
    }
    if ((ms % 20000) == 0) delay(1);   // let the ESP32 background tasks run
  }

  // ---------- Score the results ----------
  // per window: detection latency sums and counts
  float sagLat[NUM_WINDOWS] = {0}, sagShortLat[NUM_WINDOWS] = {0}, dropAlarmLat[NUM_WINDOWS] = {0};
  float dropClassLat[NUM_WINDOWS] = {0}, ocLat[NUM_WINDOWS] = {0}, durErr[NUM_WINDOWS] = {0};
  uint8_t nSag[NUM_WINDOWS] = {0}, nSagShort[NUM_WINDOWS] = {0}, nDropAlarm[NUM_WINDOWS] = {0};
  uint8_t nDropClass[NUM_WINDOWS] = {0}, nDropShortAny[NUM_WINDOWS] = {0}, nDropShortClass[NUM_WINDOWS] = {0};
  uint8_t nOc[NUM_WINDOWS] = {0}, nDur[NUM_WINDOWS] = {0};
  uint16_t faA[NUM_WINDOWS] = {0}, faB[NUM_WINDOWS] = {0}, faC[NUM_WINDOWS] = {0}, faOther[NUM_WINDOWS] = {0};

  for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
    uint32_t N = WINDOW_MS[k];
    // real events: find the first matching alarm
    for (uint16_t e = 0; e < truthCount; e++) {
      const TruthEvent &te = truth[e];
      if (te.kind == K_SPIKE || te.kind == K_NOTCH) continue;
      uint32_t from = te.onset, to = te.onset + te.dur + N + 500;
      for (uint16_t r = 0; r < recordCount; r++) {
        const ExpRecord &rc = records[r];
        if (rc.win != k || rc.detectMs < from || rc.detectMs > to) continue;
        bool isCurrent = (rc.type == FAULT_OVERCURRENT);
        if ((te.kind == K_OC) != isCurrent) continue;
        if (!isCurrent && rc.type == FAULT_SWELL) continue;
        float lat = (float)(rc.detectMs - te.onset);
        uint32_t dropT = (rc.type == FAULT_DROPOUT) ? (rc.upgradeMs ? rc.upgradeMs : rc.detectMs) : 0;
        switch (te.kind) {
          case K_SAG_LONG:
            sagLat[k] += lat; nSag[k]++;
            if (rc.endMs) { durErr[k] += (float)(rc.endMs - rc.startMs) - te.dur; nDur[k]++; }
            break;
          case K_SAG_SHORT: sagShortLat[k] += lat; nSagShort[k]++; break;
          case K_DROP_LONG:
            dropAlarmLat[k] += lat; nDropAlarm[k]++;
            if (dropT) { dropClassLat[k] += (float)(dropT - te.onset); nDropClass[k]++; }
            break;
          case K_DROP_SHORT: nDropShortAny[k]++; if (dropT) nDropShortClass[k]++; break;
          case K_OC: ocLat[k] += lat; nOc[k]++; break;
        }
        break;   // only the first matching alarm counts for detection time
      }
    }
    // every alarm that does not belong to a real event is a FALSE ALARM
    for (uint16_t r = 0; r < recordCount; r++) {
      const ExpRecord &rc = records[r];
      if (rc.win != k) continue;
      bool matched = false;
      for (uint16_t e = 0; e < truthCount && !matched; e++) {
        const TruthEvent &te = truth[e];
        if (te.kind == K_SPIKE || te.kind == K_NOTCH) continue;
        bool isCurrent = (rc.type == FAULT_OVERCURRENT);
        if ((te.kind == K_OC) != isCurrent) continue;
        if (rc.detectMs >= te.onset && rc.detectMs <= te.onset + te.dur + N + 500) matched = true;
      }
      if (matched) continue;
      if (rc.startMs < phaseB) faA[k]++;
      else if (rc.startMs < phaseC) faB[k]++;
      else if (rc.startMs < phaseD) faC[k]++;
      else faOther[k]++;
    }
  }

  // ---------- Print the results ----------
  Serial.println(F("\nTable 1 - Detection speed (mean of 5 trials, ms from fault onset to confirmed alarm)"));
  Serial.println(F("Window  | Sag 220->170V | Dropout: first alarm | Dropout: classified | Overcurrent 2->8A | Duration error (sag)"));
  for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
    Serial.printf("%4u ms | %8.0f (%u/5) | %13.0f (%u/5) | %12.0f (%u/5) | %11.0f (%u/5) | %+10.0f ms\n",
                  WINDOW_MS[k],
                  nSag[k] ? sagLat[k] / nSag[k] : -1.0f, nSag[k],
                  nDropAlarm[k] ? dropAlarmLat[k] / nDropAlarm[k] : -1.0f, nDropAlarm[k],
                  nDropClass[k] ? dropClassLat[k] / nDropClass[k] : -1.0f, nDropClass[k],
                  nOc[k] ? ocLat[k] / nOc[k] : -1.0f, nOc[k],
                  nDur[k] ? durErr[k] / nDur[k] : 0.0f);
  }
  Serial.println(F("\nTable 2 - Short real faults, false alarms and stability"));
  Serial.println(F("Window  | Short sag 150 ms | Short dropout 200 ms   | False alarms: normal / spikes / notches / other | Vrms SD | Vrms p-p"));
  for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
    float sd = nStat > 1 ? sqrtf((float)(m2[k] / (nStat - 1))) : 0;
    Serial.printf("%4u ms | detected %u/5     | alarm %u/5, as DROP %u/5 | %6u / %6u / %7u / %5u   (total %2u) | %5.2f V | %5.2f V\n",
                  WINDOW_MS[k], nSagShort[k], nDropShortAny[k], nDropShortClass[k],
                  faA[k], faB[k], faC[k], faOther[k], faA[k] + faB[k] + faC[k] + faOther[k],
                  sd, vmax[k] - vmin[k]);
  }

  // CSV for spreadsheets
  Serial.println(F("\nCSV:"));
  Serial.println(F("window_ms,sag_ms,drop_alarm_ms,drop_class_ms,oc_ms,sag_dur_err_ms,short_sag_det,short_drop_alarm,short_drop_class,fa_normal,fa_spikes,fa_notches,fa_other,fa_total,vrms_sd_V,vrms_pp_V"));
  for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
    float sd = nStat > 1 ? sqrtf((float)(m2[k] / (nStat - 1))) : 0;
    Serial.printf("%u,%.0f,%.0f,%.0f,%.0f,%.0f,%u,%u,%u,%u,%u,%u,%u,%u,%.2f,%.2f\n", WINDOW_MS[k],
                  nSag[k] ? sagLat[k] / nSag[k] : -1.0f, nDropAlarm[k] ? dropAlarmLat[k] / nDropAlarm[k] : -1.0f,
                  nDropClass[k] ? dropClassLat[k] / nDropClass[k] : -1.0f, nOc[k] ? ocLat[k] / nOc[k] : -1.0f,
                  nDur[k] ? durErr[k] / nDur[k] : 0.0f,
                  nSagShort[k], nDropShortAny[k], nDropShortClass[k], faA[k], faB[k], faC[k], faOther[k],
                  faA[k] + faB[k] + faC[k] + faOther[k], sd, vmax[k] - vmin[k]);
  }

  // ---------- Automatic verdict (based only on these simulated numbers) ----------
  // A window is "acceptable" if it has zero false alarms AND detects every real
  // fault (including the short 150 ms sags). Among acceptable windows the
  // fastest sag detection wins. If none is acceptable, the window with the
  // fewest (false alarms + missed faults) wins.
  int best = -1; float bestLat = 1e9f; int bestBad = 1000;
  for (uint8_t k = 0; k < NUM_WINDOWS; k++) {
    int missed = (5 - nSag[k]) + (5 - nSagShort[k]) + (5 - nDropAlarm[k]) + (5 - nDropShortAny[k]) + (5 - nOc[k]);
    int fa = faA[k] + faB[k] + faC[k] + faOther[k];
    int bad = missed + fa;
    float lat = nSag[k] ? sagLat[k] / nSag[k] : 1e9f;
    if (bad < bestBad || (bad == bestBad && lat < bestLat)) { best = k; bestBad = bad; bestLat = lat; }
  }
  Serial.printf("\nBest balance in THIS simulated test: %u ms window (false alarms + missed faults = %d, mean sag detection %.0f ms)\n",
                WINDOW_MS[best], bestBad, bestLat);
  Serial.println(F("Note: values are simulation results from a noise model, not real measurements."));
  Serial.println(F("=====================================================================\n"));

  // the live chain was paused: resynchronise its clock
  liveAn.nowMs = millis();
  nextSampleUs = micros();
}

// ============================================================================
// 15. SETUP AND LOOP
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_NOISE_BUTTON, INPUT_PULLUP);
  analogReadResolution(12);                  // 0..4095
  analogSetAttenuation(ADC_11db);            // full 0..3.3 V input range

  for (int k = 0; k < 256; k++) sineTable[k] = sinf(2.0f * (float)PI * k / 256.0f);

  liveSim.begin(12345);
  liveAn.reset(SRC_LIVE, millis());
#if SIMULATION_MODE
  readPotentiometers();
  potVolts = liveSim.targetVrms = analogRead(PIN_VOLTAGE_SENSOR) / 4095.0f * SIM_V_FULL_SCALE;
  potAmps  = liveSim.targetIrms = analogRead(PIN_CURRENT_SENSOR) / 4095.0f * SIM_I_FULL_SCALE;
#endif

  // short LED self-test
  digitalWrite(PIN_LED_GREEN, HIGH); digitalWrite(PIN_LED_RED, HIGH); delay(300);
  digitalWrite(PIN_LED_GREEN, LOW);  digitalWrite(PIN_LED_RED, LOW);

  printHelp();
  liveAn.nowMs = millis();
  nextSampleUs = micros();
  lastStatusMs = millis();   // first status line after 1 s of real samples
}

void loop() {
  handleSerial();
  handleButton();

  // ---- fixed-rate sampling at 1 kHz (catch up if the loop was busy) ----
  uint16_t processed = 0;
  while ((int32_t)(micros() - nextSampleUs) >= 0 && processed < MAX_CATCHUP) {
    processOneSample();
    nextSampleUs += SAMPLE_PERIOD_US;
    processed++;
  }
  if (processed >= MAX_CATCHUP && (int32_t)(micros() - nextSampleUs) > (int32_t)(10 * SAMPLE_PERIOD_US)) {
    overruns++;                              // too far behind: skip ahead
    nextSampleUs = micros();
    liveAn.nowMs = millis();
  }

#if SIMULATION_MODE
  if (millis() - lastPotMs >= 20) { lastPotMs = millis(); readPotentiometers(); }
#endif

  updateLeds();

  if (!statusPaused && millis() - lastStatusMs >= STATUS_PERIOD_MS) {
    lastStatusMs = millis();
    printStatus();
  }
}
