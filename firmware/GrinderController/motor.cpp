#include "motor.h"
#include <Arduino.h>
#include "config.h"
#include "settings.h"

static MotorPhase ph = PH_ARMING;
static int mode = MODE_MANUAL;
static bool jam = false;
static bool jamNextFwd = false;     // in PH_JAM_PAUSE: which burst comes next
static bool jamLeadIn = false;      // in PH_JAM_PAUSE: the pause before the first burst
static bool jamHold = false;        // keep cycling while the button is held
static bool jamFromPause = false;   // a grind is paused underneath the jam clear
static uint32_t jamLeadInMs = JAM_PAUSE_MS;
static uint32_t armStart, runStart, phaseStart, lastUpdate, jamStart;
static MotorPhase pausedPhase = PH_RUN;   // what a paused grind resumes into
static uint32_t pausedAt, pausedPhaseStart;
static int curStep = 0, totalSteps = 0;
static float out = 0.0f;            // actual signed output, -1..1
static int lastUs = -1;
static bool runInvert = false;      // direction latched at the start of each run
static StopReason stopReason = STOP_NONE;

// ---------------------------------------------------------------------------
// ESC signal
// ---------------------------------------------------------------------------
static int fracToUs(float f) {
  if (runInvert) f = -f;   // never follows a settings change mid-run
  const int mid = settings.escMidUs;
  const int db = settings.escDeadbandUs;
  if (f > 0.001f) {
    int span = max(0, settings.escMaxUs - mid - db);
    return mid + db + (int)lroundf(f * span);
  }
  if (f < -0.001f) {
    int span = max(0, mid - settings.escMinUs - db);
    return mid - db + (int)lroundf(f * span);
  }
  return mid;
}

static void writeUs(int us) {
  if (us == lastUs) return;
  lastUs = us;
  const uint32_t periodUs = 1000000UL / ESC_PWM_HZ;
  const uint32_t duty = (uint32_t)(((uint64_t)us << ESC_PWM_BITS) / periodUs);
  ledcWrite(PIN_ESC_SIGNAL, duty);
}

// ---------------------------------------------------------------------------
// Sequencing
// ---------------------------------------------------------------------------
static float capFrac(int pct) {
  return min(pct, settings.maxPowerPct) / 100.0f;
}

// Dial 0% = off; 1-100% spans Min power to Max power, so the lowest setting
// still has enough power to get the motor turning.
static float speedFrac() {
  if (settings.speedPct <= 0) return 0.0f;
  const float hi = settings.maxPowerPct;
  const float lo = min((float)settings.minPowerPct, hi);
  return (lo + (hi - lo) * (settings.speedPct - 1) / 99.0f) / 100.0f;
}

static void enter(MotorPhase p) {
  ph = p;
  phaseStart = millis();
}

static void startJamCycle() {
  if (settings.jamReverse) enter(PH_JAM_REV);
  else enter(PH_JAM_FWD);
}

void motor::begin() {
  ledcAttachChannel(PIN_ESC_SIGNAL, ESC_PWM_HZ, ESC_PWM_BITS, ESC_LEDC_CHANNEL);
  writeUs(settings.escMidUs);
  armStart = lastUpdate = millis();
  ph = PH_ARMING;
}

void motor::start() {
  if (ph != PH_IDLE) return;
  mode = settings.mode;
  runInvert = settings.invertDir;
  jam = false;
  runStart = millis();
  stopReason = STOP_NONE;
  if (mode == MODE_PULSE) {
    curStep = 1;
    totalSteps = settings.pulseCount;
    enter(PH_PULSE_ON);
  } else {
    curStep = totalSteps = 0;
    enter(PH_RUN);
  }
}

static bool grinding() { return ph == PH_RUN || ph == PH_PULSE_ON || ph == PH_PULSE_OFF; }

void motor::pause() {
  if (!grinding()) return;
  pausedPhase = ph;
  pausedAt = millis();
  pausedPhaseStart = phaseStart;
  ph = PH_PAUSED;
  out = 0.0f;
  writeUs(settings.escMidUs);
}

void motor::resume() {
  if (ph != PH_PAUSED) return;
  const uint32_t held = millis() - pausedAt;   // shift the timers past the pause
  runStart += held;
  phaseStart = pausedPhaseStart + held;
  ph = pausedPhase;                             // ramps up again from Min power
}

void motor::startJamClear(bool hold) {
  if (ph == PH_ARMING || jam) return;
  const bool fromGrind = grinding() || ph == PH_PAUSED;
  if (grinding()) pause();
  jamFromPause = fromGrind;
  if (!fromGrind) {
    runInvert = settings.invertDir;
    runStart = millis();
  }
  jam = true;
  jamHold = hold;
  jamStart = millis();
  stopReason = STOP_NONE;
  curStep = 1;
  totalSteps = hold ? 0 : settings.jamCycles;
  // Always start from neutral, longer if the burrs may still be spinning
  jamLeadIn = true;
  jamLeadInMs = fromGrind ? JAM_LEADIN_MS : JAM_PAUSE_MS;
  enter(PH_JAM_PAUSE);
}

static void finishJam(StopReason reason) {
  const bool backToPause = jamFromPause;
  jam = jamHold = jamFromPause = jamLeadIn = false;
  out = 0.0f;
  writeUs(settings.escMidUs);
  if (backToPause) {
    ph = PH_PAUSED;          // the grind waits for resume or stop
  } else {
    ph = PH_IDLE;
    stopReason = reason;
  }
}

void motor::endJamClear() {
  if (jam) finishJam(STOP_DONE);
}

void motor::stop(StopReason reason) {
  if (ph == PH_ARMING) return;          // already at neutral, keep arming
  bool wasBusy = (ph != PH_IDLE);
  ph = PH_IDLE;
  jam = jamHold = jamFromPause = jamLeadIn = false;
  out = 0.0f;
  writeUs(settings.escMidUs);           // straight to neutral: the ESC brakes
  if (wasBusy) stopReason = reason;
}

void motor::update() {
  const uint32_t now = millis();
  const uint32_t dt = now - lastUpdate;
  lastUpdate = now;
  const uint32_t inPhase = now - phaseStart;

  // 1. Advance the sequence
  switch (ph) {
    case PH_ARMING:
      if (now - armStart >= ESC_ARM_MS) ph = PH_IDLE;
      break;

    case PH_RUN: {
      uint32_t el = now - runStart;
      if (mode == MODE_TIMED && el >= (uint32_t)settings.timedDs * 100) stop(STOP_DONE);
      else if (mode == MODE_MANUAL && el >= (uint32_t)settings.autoStopS * 1000) stop(STOP_AUTO);
      break;
    }

    case PH_PULSE_ON:
      if (inPhase >= (uint32_t)settings.pulseOnDs * 100) {
        if (curStep >= totalSteps) stop(STOP_DONE);
        else enter(PH_PULSE_OFF);
      }
      break;

    case PH_PULSE_OFF:
      if (inPhase >= (uint32_t)settings.pulseOffDs * 100) {
        curStep++;
        enter(PH_PULSE_ON);
      }
      break;

    case PH_JAM_REV:
      if (inPhase >= (uint32_t)settings.jamRevDs * 100) {
        jamNextFwd = true;
        enter(PH_JAM_PAUSE);
      }
      break;

    case PH_JAM_FWD:
      if (inPhase >= (uint32_t)settings.jamFwdDs * 100) {
        jamNextFwd = false;
        enter(PH_JAM_PAUSE);
      }
      break;

    case PH_JAM_PAUSE:
      if (inPhase >= (jamLeadIn ? jamLeadInMs : (uint32_t)JAM_PAUSE_MS)) {
        if (jamLeadIn) {
          jamLeadIn = false;
          startJamCycle();
        } else if (jamNextFwd) {
          enter(PH_JAM_FWD);
        } else if (!jamHold && curStep >= totalSteps) {
          finishJam(STOP_DONE);
        } else {
          curStep++;
          startJamCycle();
        }
      }
      break;

    default:
      break;
  }
  // A held jam button is a dead-man control, but cap it in case the touch sticks
  if (jam && jamHold && now - jamStart >= JAM_HOLD_MAX_MS) finishJam(STOP_AUTO);

  // 2. Work out the target output for the current phase
  float target = 0.0f;
  float rampMs = FAST_RAMP_MS;
  switch (ph) {
    case PH_RUN:      target = speedFrac(); rampMs = settings.rampDs * 100.0f; break;
    case PH_PULSE_ON: target = speedFrac(); break;
    case PH_JAM_FWD:  target = capFrac(settings.jamPowerPct); break;
    case PH_JAM_REV:  target = -capFrac(settings.jamPowerPct); break;
    default:          target = 0.0f; break;
  }

  // 3. Slew: ramp up gently, slow down immediately, and always pass through
  //    neutral on a direction change.
  if (target == 0.0f || (out != 0.0f && (target > 0) != (out > 0))) {
    out = 0.0f;
  }
  if (fabsf(target) <= fabsf(out)) {
    out = target;
  } else {
    // Start from Min power rather than creeping up through the range where
    // the motor would just sit there stalled
    const float floorFrac = min(settings.minPowerPct / 100.0f, fabsf(target));
    if (fabsf(out) < floorFrac) out = (target > 0) ? floorFrac : -floorFrac;
    float stepAmt = (rampMs <= 0.0f) ? 1.0f : dt / rampMs;
    if (target > 0) out = min(target, out + stepAmt);
    else            out = max(target, out - stepAmt);
  }

  writeUs(fracToUs(out));
}

MotorPhase motor::phase()      { return ph; }
bool motor::armed()            { return ph != PH_ARMING; }
bool motor::busy()             { return ph != PH_ARMING && ph != PH_IDLE; }
bool motor::isPaused()         { return ph == PH_PAUSED; }
bool motor::isJamClear()       { return jam; }
bool motor::isJamHold()        { return jam && jamHold; }
int motor::activeMode()        { return mode; }

uint32_t motor::elapsedMs() {
  if (!busy()) return 0;
  const bool frozen = ph == PH_PAUSED || (jam && jamFromPause);   // a paused grind's clock stops
  return (frozen ? pausedAt : millis()) - runStart;
}
int motor::step()              { return curStep; }
int motor::steps()             { return totalSteps; }
int motor::outputPct()         { return (int)lroundf(out * 100.0f); }
int motor::pulseUs()           { return lastUs; }

uint32_t motor::remainingMs() {
  uint32_t total = (uint32_t)settings.timedDs * 100;
  uint32_t el = elapsedMs();
  return el >= total ? 0 : total - el;
}

StopReason motor::takeStopReason() {
  StopReason r = stopReason;
  stopReason = STOP_NONE;
  return r;
}
