//============================================================
// Slice_BUCK - P-FET high-side buck, 0-12 V from the 12 V bus
// PWM on D9 (Timer1 OC1A, 31.25 kHz, 9-bit), Vout sensed on A0
// through a 20.0k / 10.0k divider (A0 = Vout / 3).
// D9 high = Q1 on. D9 low or floating = Q1 off.
// Serial control; SETV regulates Vout on A0 (PI loop, slew limit,
// over- and under-voltage cut-off, bus cut-off). Timer0 (millis) is untouched.
// The analog comparator (D6, D7) turns D9 off within microseconds when the
// 12 V falls under about 8.8 V.
// The bus e-stop on D2 (LOW = stop) turns the output off; it takes
// the line HIGH again and a new ON to restart.
// A hardware watchdog resets the Nano if the loop hangs: D9 floats, so
// Q1 goes off, and the sketch starts with the output off.
//============================================================
#include <avr/wdt.h>
#include <bread_slice_core.h>
#include <bsc_parse.h>
#include <bsc_status_led.h>

//---------------- Config & Pins ----------------
const uint8_t PIN_FB  = A0;     // divider tap
const uint8_t PIN_PWM = 9;      // OC1A -> R2 -> Q3 gate driver
const uint8_t PIN_ESTOP = 2;    // U2's buffered e-stop, LOW = stop
const uint8_t PIN_BUS = A3;     // the 12 V bus / 3.5, the same node as D7
const uint8_t PIN_BUS_REF = 6;  // AIN0: +5V / 2
const uint8_t PIN_BUS_CMP = 7;  // AIN1: the bus / 3.5

// No internal pull-up: it would hold an open line at run
bsc::EStop estop(PIN_ESTOP, bsc::EStop::NoPullUp);
bsc::StatusLed statusLed;       // D1 on D5

// ADC & supply
const float ADC_REF_V   = 5.0f; // Nano default AREF (+5V rail)
const int   ADC_MAX     = 1023;

// Divider (Vout -->[R_TOP]--> A0 -->[R_BOT]--> GND), R7 / R8
float R_TOP_OHM = 20000.0f;     // R7, set via SETTOP to calibrate
const float R_BOT_OHM = 10000.0f; // R8
// SETTOP's range, 15 % each way: 1 % resistors and a 5 V rail (the ADC
// reference) from 4.6 to 5.4 V. A low value makes Vout read low, and at
// 16000 a full-scale A0 is 13 V, so the OV_ABS cut-off could never trip.
const long R_TOP_MIN = 17000;
const long R_TOP_MAX = 23000;

// PWM: Timer1 mode 14 (fast PWM, TOP = ICR1), no prescaler
const uint16_t PWM_TOP      = 511;   // 16 MHz / 512 = 31.25 kHz
const uint16_t PWM_FULL_MIN = 496;   // ~97 %: from here on drive 100 %
uint16_t duty = 0;                   // 0..PWM_TOP as applied
int openDuty = 0;                    // SET request, 0..PWM_TOP
// SET's duty goes up by at most this per 1 ms control step, from the duty in
// use, and down at once. A step to 100 % rings L2 and C9: about 20 V on J2,
// and more current in L2 than its 5.5 A rating.
const uint8_t OPEN_STEP = 5;
bool enabled = false;

// Regulation (SETV)
const float VOUT_MAX     = 12.0f;   // highest SETV accepted
const float OV_MARGIN    = 1.0f;    // cut off if Vout > setpoint + this
const float OV_ABS       = 13.0f;   // or above this in any mode
const float OV_FALLING   = 0.1f;    // with duty 0, Vout falling this far is no fault
const uint8_t OV_COUNT   = 50;      // consecutive 1 ms samples
// Or this long over the setpoint without such a fall: a fault that was there at
// ON. R9 takes 0.1 V off 50 mF in 4.8 s at 1 V, and faster above that.
const uint16_t OV_HELD   = 5000;    // consecutive 1 ms samples
// Cut off if Vout reads under this part of the setpoint at full duty: A0
// has lost Vout (R7 open, R8 shorted), or the 12 V is missing or low. On a 4 V
// bus with 3 A drawn Vout is 46 to 51 % of the setpoint, and a Nano on USB
// alone, at 4.35 V or more, reads that as 53 to 59 %. A 9.8 V bus at 3 A still
// gives 9.5 V, 79 % of the highest setpoint.
const float UV_PART      = 0.6f;
const uint16_t UV_COUNT  = 500;     // consecutive 1 ms samples
// Cut off sooner if A0 reads 0 at more duty than any start needs. In
// simulation only a 5 mOhm short still read 0 at 48 counts, for 1 ms.
const float DEAD_V       = 0.036f;  // up to 2 ADC counts, for A0's leakage in R8
const uint16_t DEAD_DUTY = 48;      // counts, 9.4 %
const uint8_t DEAD_COUNT = 10;      // consecutive 1 ms samples
const float SLEW_V_PER_S = 5.0f;    // setpoint ramp
const float KP           = 4.0f;    // counts per volt
const float KI           = 2.5f;    // counts per volt per 1 ms sample
// The duty that SETV may reach, in counts: what 3 A takes from a 9.8 V bus,
// (Vout + 1.3 V) / 9.8 V, where 1.3 V covers D2, Q1 and L2 with some to spare.
// At 100 % a bus that comes back from a dip rings the output to over twice 5 V
// before the 1 ms loop can react.
const float CEIL_PER_V   = 52.0f;
const float CEIL_BASE    = 68.0f;
// Vout this far above the setpoint: the integrator unwinds faster, or a load
// that is switched off leaves Vout too high for longer, near SETV 8 long
// enough for the 1 V cut-off. Faster still, Vout dips deeper afterwards.
const float HIGH_MARGIN  = 0.25f;
const float KI_DOWN      = 4.0f;    // times KI
uint16_t dutyMax = PWM_TOP;         // this ceiling, as last applied
// Where nothing caps the duty (SET, and SETV near 12 V) the same line is the
// least Vout that a duty gives: 9.8 V in, 3 A out. Cut off under this part of
// it: the bus is gone or low, and its return would ring L2 and C9. A load step
// of 3 A never read that low in simulation.
const float BUS_PART     = 0.9f;
const uint8_t BUS_COUNT  = 3;       // consecutive 1 ms samples
// The comparator watches the bus: D7 (bus / 3.5) against D6 (+5V / 2), so it trips at
// 1.75 x +5V, 8.8 V. Its interrupt turns D9 off and sets busCut, and applyDuty() keeps D9
// low from then on. Only ON clears it. It is armed only while the output is on.
volatile bool busCut = false;
const float BUS_DIV = 3.5f;         // (R15 + R16 + R17) / R17
// A3 is the same node: 512 counts are the comparator's limit, 498 to 526 with its offset,
// R18, R19 and the leakage. ON wants the bus over that, so that it cannot sit on the limit.
const int BUS_ON_RAW = 530;         // 9.1 V
// Under this the comparator should have tripped: D6 has lost its half of +5V.
const int BUS_LOW_RAW = 490;        // 8.4 V
const uint8_t BUS_LOW_COUNT = 3;    // consecutive 1 ms samples
uint8_t busLowHits = 0;
// A second line, which needs neither pin: the 5 V buck (U1) stops when the bus is under 6.1 to
// 7.4 V, and +5V then falls to what USB gives through the Nano's diode. The Nano's own
// reference (1.1 V), read against +5V, sees that: its reading goes up by 6 counts of
// about 225 when +5V falls by 2.6 %.
const uint8_t RAIL_RISE  = 6;       // counts over railRef
const uint8_t RAIL_COUNT = 2;       // consecutive 1 ms samples
const uint16_t RAIL_SLOW = 1000;    // railRef moves by 1 count in so many ms
uint16_t railRef = 0;     // the reading with the bus on
uint8_t railHits = 0;
bool  regulate  = false;
float v_target  = 0.0f;   // requested
float v_ramp    = 0.0f;   // slewed setpoint the loop follows
float integ     = 0.0f;   // integrator, counts
uint8_t ovHits  = 0;
uint16_t ovHeld = 0;
bool    ovOn    = false;  // over the setpoint, and not only discharging
float   ovFrom  = 0.0f;   // Vout that a fall or a rise is measured from
uint16_t uvHits = 0;
uint8_t deadHits = 0;
uint8_t busHits = 0;
bool  tripped = false;    // a cut-off or lost input, until ON

// Timing
const unsigned long CTRL_MS  = 1;
const unsigned long PRINT_MS = 1000;
unsigned long t_lastCtrl  = 0;
unsigned long t_lastPrint = 0;

// STATUS is built in RAM at most one float field per loop pass (a float
// print takes up to 0.6 ms here) and sent at most 16 bytes per pass,
// never more than Serial.availableForWrite(), so the 1 ms control step
// never waits on the 64-byte TX buffer. 16 bytes a pass outruns the
// 11.5 bytes/ms of 115200 baud. The longest line is 145 bytes (full
// scale on A0 and A3 under SETV).
struct LineBuf : public Print {
  char b[160];
  uint8_t len = 0, sent = 0;
  size_t write(uint8_t c) override {
    if (len >= sizeof b) return 0;
    b[len++] = c;
    return 1;
  }
} statusOut;
const uint8_t STATUS_CHUNK = 16;
uint8_t statusPart = 0;    // next part of the line to format, 0 = none
bool statusWanted = false;
int statusRaw;

bool statusBusy() { return statusPart || statusOut.sent < statusOut.len; }

void drainStatus() {
  int n = min(Serial.availableForWrite(), statusOut.len - statusOut.sent);
  n = min(n, STATUS_CHUNK);
  if (n > 0) {
    Serial.write((const uint8_t *)statusOut.b + statusOut.sent, n);
    statusOut.sent += n;
  }
}

//---------------- PWM ----------------
void pwmInit() {
  digitalWrite(PIN_PWM, LOW);
  pinMode(PIN_PWM, OUTPUT);
  TCCR1A = _BV(WGM11);                           // OC1A disconnected for now
  TCCR1B = _BV(WGM13) | _BV(WGM12) | _BV(CS10);  // mode 14, clk/1
  ICR1   = PWM_TOP;
  OCR1A  = 0;
}

// The bus has fallen under the comparator's limit.
ISR(ANALOG_COMP_vect) {
  TCCR1A &= ~_BV(COM1A1);
  digitalWrite(PIN_PWM, LOW);
  busCut = true;
}

// Apply a duty in counts. 0 and >= PWM_FULL_MIN disconnect OC1A and
// drive the pin, so there is no 1-clock glitch at 0 and no off-time
// too short for the gate driver to turn Q1 off near 100 %.
// Nothing else writes D9, and the comparator's interrupt cannot come between
// the look at busCut and the write.
void applyDuty(int d) {
  noInterrupts();
  if (!enabled || busCut || d <= 0) {
    duty = 0;
    TCCR1A &= ~_BV(COM1A1);
    digitalWrite(PIN_PWM, LOW);
  } else if (d >= (int)PWM_FULL_MIN) {
    duty = PWM_TOP;
    TCCR1A &= ~_BV(COM1A1);
    digitalWrite(PIN_PWM, HIGH);
  } else {
    duty = (uint16_t)d;
    OCR1A = duty;
    TCCR1A |= _BV(COM1A1);
  }
  interrupts();
}

void busWatchInit() {
  pinMode(PIN_BUS_REF, INPUT);
  pinMode(PIN_BUS_CMP, INPUT);
  DIDR1 = _BV(AIN1D) | _BV(AIN0D);   // no digital input on D6 and D7
  ACSR = _BV(ACIS1) | _BV(ACIS0);    // on the rise of ACO: D6 over D7. Not armed
}

// For ON, with the output off: the interrupt cannot come before the write to ACSR.
// False if the bus is under the limit now: no edge would come then.
bool armBusWatch() {
  busCut = false;
  ACSR |= _BV(ACI) | _BV(ACIE);  // ACI = 1 drops an edge from before
  return !(ACSR & _BV(ACO));
}

// The output off, as OFF does it. The mode and setpoint stay.
void outputOff() {
  enabled = false;
  integ = 0.0f;
  ACSR &= ~_BV(ACIE);
  applyDuty(0);
}

//---------------- Helpers ----------------
float adcToVolts(int raw) {
  return (raw * ADC_REF_V) / ADC_MAX;
}

float estimateVout(float v_fb) {
  return v_fb * (1.0f + (R_TOP_OHM / R_BOT_OHM));
}

float readVout() {
  return estimateVout(adcToVolts(analogRead(PIN_FB)));
}

float busVolts(int raw) {
  return adcToVolts(raw) * BUS_DIV;
}

// One conversion against +5V, of a channel that analogRead() does not take.
uint16_t convert(uint8_t mux) {
  ADMUX = _BV(REFS0) | mux;
  ADCSRA |= _BV(ADSC);
  while (ADCSRA & _BV(ADSC)) {}
  return ADC;
}

// GND first, so that what A0 left in the sampling capacitor does not count. The first
// reading of the reference may be wrong (ATmega328P data sheet, 24.4).
uint16_t readRail() {
  convert(0x0F);
  convert(0x0E);
  return convert(0x0E);
}

// True if +5V has just fallen: the bus is gone or low.
// railRef follows the middle of the readings slowly, and a clear rise of +5V at once.
bool railFell() {
  static uint16_t slow = 0;
  const uint16_t rail = readRail();
  if (rail < railRef + RAIL_RISE) railHits = 0;
  else if (railHits < RAIL_COUNT) railHits++;
  if (rail + RAIL_RISE <= railRef) railRef--;
  if (++slow >= RAIL_SLOW) {
    slow = 0;
    if (rail > railRef) railRef++;
    else if (rail < railRef) railRef--;
  }
  return railHits >= RAIL_COUNT;
}

// Turns the output off as OFF does: the mode and setpoint stay, and nothing
// restarts until ON.
void shutdownOutput(const __FlashStringHelper *why, float v) {
  outputOff();
  // output is off: finish any STATUS line so ERR starts a line of its own
  while (statusPart) formatStatusPart();
  Serial.write((const uint8_t *)statusOut.b + statusOut.sent, statusOut.len - statusOut.sent);
  statusOut.sent = statusOut.len;
  Serial.print(F("ERR: "));
  Serial.print(why);
  Serial.print(F(" vout:"));
  Serial.print(v, 2);
  Serial.println(F("V, output off"));
  markStale();
}

// Bytes that came before the output was cut off, or before a stop was released.
// Only a line begun after that may run: half an ON left waiting would otherwise
// turn the output on again with the next line end.
String rxLine;             // the line in hand
bool rxTooLong = false;
uint8_t rxOld = 0;         // how many of the unread bytes are from before
bool rxStale = false;      // the line in hand has one

void markStale() {
  rxOld = Serial.available();
  rxStale = rxLine.length() > 0 || rxTooLong;
}

void onEstop(bsc::EStop::Event e) {
  if (e == bsc::EStop::Pressed) shutdownOutput(F("ESTOP"), readVout());
  else if (e == bsc::EStop::Released) markStale();
}

// The comparator has turned D9 off: say so.
bool busTripped() {
  if (!busCut || !enabled) return false;
  tripped = true;
  shutdownOutput(F("BUS DIP"), readVout());
  return true;
}

// 1 ms control step: bus and over-voltage checks always; under-voltage check and
// PI loop under SETV
void controlStep() {
  const bool noBus = railFell();
  float v = readVout();
  const bool busLow = analogRead(PIN_BUS) < BUS_LOW_RAW;
  if (!enabled || !busLow) busLowHits = 0;
  else if (busLowHits < BUS_LOW_COUNT) busLowHits++;

  if (busTripped()) return;
  if (enabled && busLowHits >= BUS_LOW_COUNT) {
    tripped = true;
    shutdownOutput(F("BUS LOW"), v);
    return;
  }

  if (enabled && noBus) {
    tripped = true;
    shutdownOutput(F("BUS"), v);
    return;
  }
  if (enabled) {
    // Over the slewed setpoint for that long, counted from when the stage was
    // still switching, or when Vout has risen that far with the duty at 0. Once
    // the loop has the duty at 0, a falling Vout is only the output capacitor
    // discharging, not a fault; one that stays up is.
    // ON takes what it finds for a charged output, which falls in time too.
    if (!regulate || v <= v_ramp + OV_MARGIN) {
      ovOn = false;
      ovHeld = 0;
    } else if (duty > 0 || v > ovFrom + OV_MARGIN || ++ovHeld >= OV_HELD) {
      ovOn = true;
    }
    if (duty > 0) {
      ovFrom = v;
    } else if (v < ovFrom - OV_FALLING) {
      ovFrom = v;
      ovHeld = 0;
      if (v <= OV_ABS) ovHits = 0;
    }
    bool ov = v > OV_ABS || ovOn;
    ovHits = ov ? (ovHits < 255 ? ovHits + 1 : 255) : 0;
    if (ovHits >= OV_COUNT) {
      ovHits = 0;
      tripped = true;
      shutdownOutput(F("OV"), v);
      return;
    }
    bool uv = regulate && duty >= dutyMax && v < v_ramp * UV_PART;
    uvHits = uv ? uvHits + 1 : 0;
    bool dead = regulate && duty >= DEAD_DUTY && v < DEAD_V;
    deadHits = dead ? deadHits + 1 : 0;
    bool low = (!regulate || dutyMax == PWM_TOP) &&
               v < BUS_PART * (duty - CEIL_BASE) / CEIL_PER_V;
    busHits = low ? busHits + 1 : 0;
    if (uvHits >= UV_COUNT || deadHits >= DEAD_COUNT || busHits >= BUS_COUNT) {
      uvHits = 0;
      deadHits = 0;
      busHits = 0;
      tripped = true;
      shutdownOutput(F("UV"), v);
      return;
    }
  }
  if (!enabled) return;
  if (!regulate) {
    if (duty < openDuty) applyDuty(min(duty + OPEN_STEP, openDuty));
    return;
  }

  // slew the setpoint toward the target
  const float step = SLEW_V_PER_S * (CTRL_MS / 1000.0f);
  if (v_ramp < v_target) v_ramp = min(v_ramp + step, v_target);
  else if (v_ramp > v_target) v_ramp = max(v_ramp - step, v_target);

  float top = v_ramp * CEIL_PER_V + CEIL_BASE;
  dutyMax = top < PWM_FULL_MIN ? (uint16_t)top : PWM_TOP;
  float e = v_ramp - v;
  integ += KI * e * (e < -HIGH_MARGIN ? KI_DOWN : 1.0f);
  integ = constrain(integ, 0.0f, (float)dutyMax);  // anti-windup
  float u = integ + KP * e;
  applyDuty((int)constrain(u, 0.0f, (float)dutyMax));
}

// Format the next part of the STATUS line, at most one float field;
// statusPart returns to 0 when the line is complete.
void formatStatusPart() {
  switch (statusPart++) {
    case 1:
      statusRaw = analogRead(PIN_FB);
      statusOut.len = statusOut.sent = 0;
      statusOut.print(F("STATUS | run:"));
      statusOut.print(enabled ? "1" : "0");
      statusOut.print(F(" estop:"));
      statusOut.print(estop.asserted() ? "1" : "0");
      statusOut.print(F(" mode:"));
      statusOut.print(regulate ? F("SETV") : F("SET"));
      statusOut.print(F(" duty:"));
      statusOut.print(duty);
      statusOut.print(F("/"));
      statusOut.print(PWM_TOP);
      statusOut.print(F(" raw:"));
      statusOut.print(statusRaw);
      break;
    case 2:
      statusOut.print(F(" v_fb:"));
      statusOut.print(adcToVolts(statusRaw), 3);
      break;
    case 3:
      statusOut.print(F("V r_top:"));
      statusOut.print(R_TOP_OHM, 0);
      break;
    case 4:
      statusOut.print(F(" r_bot:"));
      statusOut.print(R_BOT_OHM, 0);
      break;
    case 5:
      statusOut.print(F(" est_vout:"));
      statusOut.print(estimateVout(adcToVolts(statusRaw)), 3);
      statusOut.print(F("V"));
      if (!regulate) {
        statusOut.print(F(" target:"));  // of duty:, which ramps up to it
        statusOut.print(openDuty);
        statusOut.print(F("/"));
        statusOut.print(PWM_TOP);
        statusPart = 8;
      }
      break;
    case 6:
      statusOut.print(F(" target:"));
      statusOut.print(v_target, 2);
      break;
    case 7:
      statusOut.print(F("V ramp:"));
      statusOut.print(v_ramp, 2);
      statusOut.print(F("V"));
      break;
    default:
      statusOut.print(F(" bus:"));
      statusOut.print(busVolts(analogRead(PIN_BUS)), 1);
      statusOut.println(F("V"));
      statusPart = 0;
      break;
  }
}

const char HELP[] = "CMDS: ON | OFF | SET <0-255> | SETV <0-12 V> | SETTOP <ohm> | STATUS";

uint8_t offSeen = 0;  // letters of an OFF at the end of what was read

// Follows every byte of the lines. At the end of one that ends in OFF it turns the
// output off, whatever is before it, and returns true: refused behind a cut line, it
// would leave the output on.
bool takeOff(char c) {
  if (c == '\0' || (offSeen == 3 && (c == ' ' || c == '\t'))) return false;
  c = toupper(c);
  if (offSeen == 3 && (c == '\n' || c == '\r')) {
    offSeen = 0;
    outputOff();
    Serial.println(F("OK: OFF"));
    return true;
  }
  offSeen = c == 'O' ? 1 : c == 'F' && (offSeen == 1 || offSeen == 2) ? offSeen + 1 : 0;
  return false;
}

void handleLine(String s, bool stale) {
  s.trim();
  if (stale) {
    Serial.println(F("ERR: STALE, send it again"));
    return;
  }
  if (s.length() == 0) return;

  if (s.equalsIgnoreCase("ON")) {
    if (estop.asserted()) { Serial.println(F("ERR: ESTOP")); return; }
    const int bus = analogRead(PIN_BUS);
    if (busTripped()) return;  // since this pass began
    // On already: the watch is armed, and arming it again could drop a dip
    if (!enabled) {
      const bool low = bus < BUS_ON_RAW;
      // The bus reads high enough, but the comparator says low: D6, D7 or their parts.
      if (low || !armBusWatch()) {
        outputOff();
        tripped = true;
        Serial.print(low ? F("ERR: BUS LOW bus:") : F("ERR: BUS WATCH bus:"));
        Serial.print(busVolts(bus), 1);
        Serial.println(F("V, output off"));
        return;
      }
    }
    enabled = true;
    ovHits = 0;
    uvHits = 0;
    deadHits = 0;
    busHits = 0;
    tripped = false;
    ovFrom = readVout();  // perhaps a charged output
    if (regulate) { v_ramp = ovFrom; integ = duty; }
    Serial.println(F("OK: ON"));
    return;
  }
  if (s.startsWith("SETV ")) {
    float v;
    if (!bsc::parseFloat(s.c_str() + 5, 0.0f, VOUT_MAX, &v)) { Serial.println(F("ERR: SETV 0-12")); return; }
    if (!regulate) { v_ramp = readVout(); integ = duty; }
    regulate = true;
    v_target = v;
    Serial.print(F("OK: V="));
    Serial.println(v_target, 2);
    return;
  }
  if (s.startsWith("SET ")) {
    // open loop: 0-255 scaled onto the 9-bit timer
    long val;
    if (!bsc::parseLong(s.c_str() + 4, 0, 255, &val)) { Serial.println(F("ERR: SET 0-255")); return; }
    regulate = false;
    openDuty = (int)((val * PWM_TOP + 127) / 255);
    if (duty > openDuty) applyDuty(openDuty);  // up in controlStep()
    Serial.print(F("OK: PWM="));
    Serial.println(val);
    return;
  }
  if (s.startsWith("SETTOP ")) {
    long rt;
    if (!bsc::parseLong(s.c_str() + 7, R_TOP_MIN, R_TOP_MAX, &rt)) { Serial.println(F("ERR: SETTOP 17000-23000")); return; }
    R_TOP_OHM = (float)rt;
    Serial.print(F("OK: RTOP="));
    Serial.println(rt);
    return;
  }
  if (s.equalsIgnoreCase("STATUS")) {
    statusWanted = true;
    return;
  }

  Serial.println(HELP);
}

//---------------- Serial input ----------------
const uint8_t LINE_MAX_CHARS = 80;
const unsigned long RX_IDLE_MS = 100;
const unsigned long RX_LINE_MS = 5000;  // a line that stops for longer is dropped
bool rxOverrun = false;    // dropping input until the line is idle
unsigned long t_lastRx = 0;

// A full receive buffer may have lost bytes, and what is left can join up
// into a command that was never sent, such as a higher SETV. So nothing
// from before the line has been idle for RX_IDLE_MS is used. The lost
// bytes may have been an OFF, or a lower setpoint, so the output goes off.
// The core gives no sign of a loss, but the buffer stays full until it is
// read, so this runs every pass, whatever else holds commands back.
void pollOverrun() {
  if (!rxOverrun) {
    if (Serial.available() < SERIAL_RX_BUFFER_SIZE - 1) return;
    rxOverrun = true;
    rxLine = "";
    rxTooLong = false;
    tripped = true;
    shutdownOutput(F("OVERRUN"), readVout());
    rxStale = false;
    t_lastRx = millis();
  }
  while (Serial.available()) {
    Serial.read();
    t_lastRx = millis();
  }
  if (millis() - t_lastRx >= RX_IDLE_MS) {
    rxOverrun = false;
    rxOld = 0;  // those were dropped with the rest
  }
}

// Half a line would wait for ever: its rest, or just a line end, would run it hours
// later. So it is dropped once it has waited for RX_LINE_MS, also if nothing more comes.
// Only an OFF at its end counts, and half an OFF with its rest. n is how many bytes wait:
// asked again, a byte that came in between would be read without this check.
bool dropCut(int n) {
  static unsigned long lastByte = 0;
  const bool cut = !n && (rxLine.length() || rxTooLong) && millis() - lastByte >= RX_LINE_MS;
  if (n || cut) lastByte = millis();
  if (!cut) return false;
  rxLine = "";
  rxTooLong = false;
  rxStale = false;
  if (offSeen == 3) takeOff('\n');
  else Serial.println(F("ERR: line cut, send it again"));
  return true;
}

// At most one line per loop pass, so a flood of commands cannot hold off the
// e-stop or the control step.
void pollSerial() {
  int n = Serial.available();
  if (dropCut(n)) return;
  while (n--) {
    char c = (char)Serial.read();
    if (rxOld) {
      rxOld--;
      rxStale = true;
    }
    if (takeOff(c)) {
      rxLine = "";
      rxTooLong = false;
      rxStale = false;
      return;
    }
    if (c != '\n' && c != '\r') {
      // a zero byte would end the line early
      if (c != '\0' && rxLine.length() < LINE_MAX_CHARS) rxLine += c;
      else rxTooLong = true;
      continue;
    }
    const bool empty = !rxLine.length() && !rxTooLong, stale = rxStale;
    rxStale = false;
    if (empty) continue;
    if (rxTooLong) Serial.println(stale ? F("ERR: STALE, send it again") : F("ERR: line too long"));
    else handleLine(rxLine, stale);
    rxLine = "";
    rxTooLong = false;
    return;
  }
}

//---------------- Arduino ----------------
// What reset the Nano, from the flags in MCUSR. optiboot clears them before the
// sketch starts, so behind it this is usually "unknown".
const __FlashStringHelper *resetCause(uint8_t flags) {
  if (flags & _BV(WDRF)) return F("watchdog");
  if (flags & _BV(PORF)) return F("power-on");
  if (flags & _BV(BORF)) return F("brown-out");
  if (flags & _BV(EXTRF)) return F("reset pin");
  return F("unknown");
}

void setup() {
  // The flag of a watchdog reset keeps the watchdog on, at 16 ms, whatever
  // wdt_disable() does. Without a bootloader nothing else clears it.
  const uint8_t resetFlags = MCUSR;
  MCUSR = 0;
  wdt_disable();
  pwmInit();               // Q1 stays off
  busWatchInit();
  estop.begin();
  statusLed.begin();
  statusLed.set(bsc::StatusLed::Boot);
  Serial.begin(115200);
  // sampled through the boot second, so a line held LOW at power-up is
  // asserted before loop() runs
  bsc::bootWait(estop, 1000, onEstop);
  railRef = readRail();
  // on a line of its own even if a reset cut one short, and with what a
  // reset loses, so a controller can tell that one happened
  Serial.println();
  Serial.print(F("Buck ready. Reset: "));
  Serial.print(resetCause(resetFlags));
  Serial.print(F(". Output off, SET 0, SETTOP "));
  Serial.print(R_TOP_OHM, 0);
  Serial.print(F(". "));
  Serial.println(HELP);
  // the longest loop pass is about 12 ms: a stop that finishes a STATUS line
  wdt_enable(WDTO_250MS);
}

void loop() {
  wdt_reset();
  onEstop(estop.poll(millis()));
  statusLed.set(bsc::StatusLed::stateFor(estop.asserted(), tripped));

  pollOverrun();

  // commands wait until STATUS is out and the TX buffer is empty, so a
  // reply never lands inside a STATUS line, and one of up to 63 bytes
  // never waits for room
  if (!rxOverrun && !statusBusy() && Serial.availableForWrite() == SERIAL_TX_BUFFER_SIZE - 1)
    pollSerial();

  unsigned long now = millis();
  if (now - t_lastCtrl >= CTRL_MS) {
    t_lastCtrl = now;
    controlStep();
  }
  if (now - t_lastPrint >= PRINT_MS) {
    t_lastPrint = now;
    statusWanted = true;
  }
  if (statusWanted && !statusBusy()) {
    statusWanted = false;
    statusPart = 1;
  }
  if (statusPart) formatStatusPart();
  drainStatus();
}
