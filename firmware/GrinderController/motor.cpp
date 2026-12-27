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
static int curStep = 0, totalSteps = 0;   // the grind's profile steps
static int jamStep = 0, jamSteps = 0;     // jam clear cycles (kept apart: a paused profile resumes after)
static int profIdx = 0;             // profile step under way
static Profile runProfile;          // the profile being run: a copy, so editing profiles can't touch a run
static bool runSmooth = false;      // smooth steps, latched at the start of the run
static float profPct = 0.0f;        // profile speed right now (dial %)
static float out = 0.0f;            // actual signed output, -1..1
static int lastUs = -1;
static bool runInvert = false;      // direction latched at the start of each run
static bool coasting = false;       // ramping out after a grind stopped or paused
static float coastPerMs = 0.0f;     // output drop per ms while coasting
static StopReason stopReason = STOP_NONE;
static bool lastGrind = false;      // the last stop ended a grind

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
// still has enough power to get the motor turning. Profile steps use the same scale.
static float speedFrac(float pct) {
  if (pct < 0.5f) return 0.0f;
  const float hi = settings.maxPowerPct;
  const float lo = min((float)settings.minPowerPct, hi);
  return (lo + (hi - lo) * max(0.0f, pct - 1.0f) / 99.0f) / 100.0f;
}

// Profile: run time at which step i ends
static uint32_t profileEndMs(int i) {
  uint32_t ms = 0;
  for (int k = 0; k <= i; k++) ms += (uint32_t)runProfile.steps[k].ds * 100;
  return ms;
}

// The profile's speed at run time el. With smooth steps it glides from each
// step's speed to the next one's over the step; the last step holds its speed.
static float profileSpeedAt(uint32_t el) {
  const ProfileStep& st = runProfile.steps[profIdx];
  if (!runSmooth || profIdx + 1 >= runProfile.count) return st.pct;
  const uint32_t start = profIdx ? profileEndMs(profIdx - 1) : 0;
  const float f = constrain((el - start) / (st.ds * 100.0f), 0.0f, 1.0f);
  return st.pct + (runProfile.steps[profIdx + 1].pct - st.pct) * f;
}

// Move on to whichever step the run clock is in; false once the last one is over
static bool profileAdvance(uint32_t el) {
  while (profIdx < runProfile.count && el >= profileEndMs(profIdx)) profIdx++;
  if (profIdx >= runProfile.count) return false;
  curStep = profIdx + 1;
  return true;
}

static void enter(MotorPhase p) {
  ph = p;
  phaseStart = millis();
}

// Soft stop: ramp the output out over SOFT_STOP_MS rather than cutting to
// neutral. A new run or a jam burst takes over from wherever it has got to.
static void beginCoast() {
  if (out == 0.0f || SOFT_STOP_MS <= 0) {
    coasting = false;
    out = 0.0f;
    writeUs(settings.escMidUs);
    return;
  }
  if (!coasting) coastPerMs = fabsf(out) / SOFT_STOP_MS;   // a ramp-out under way keeps its pace
  coasting = true;
}

static void cutToNeutral() {
  coasting = false;
  out = 0.0f;
  writeUs(settings.escMidUs);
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
  counters.grinds++;
  if (mode == MODE_PROFILE) {
    runProfile = activeProfile();
    runSmooth = settings.smoothSteps;
    profIdx = 0;
    totalSteps = runProfile.count;
    profileAdvance(0);
    profPct = runProfile.steps[0].pct;
    enter(PH_PROFILE);
  } else {
    curStep = totalSteps = 0;
    enter(PH_RUN);
  }
}

static bool grinding() { return ph == PH_RUN || ph == PH_PROFILE; }

void motor::pause() {
  if (!grinding()) return;
  pausedPhase = ph;
  pausedAt = millis();
  pausedPhaseStart = phaseStart;
  ph = PH_PAUSED;
  beginCoast();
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
  cutToNeutral();            // something's stuck: let go now rather than ramping out
  jamFromPause = fromGrind;
  if (!fromGrind) {
    runInvert = settings.invertDir;
    runStart = millis();
    mode = settings.mode;      // what the home screen shows underneath the jam clear
    runProfile = activeProfile();
    profIdx = 0;
    profPct = runProfile.steps[0].pct;
  }
  jam = true;
  jamHold = hold;
  jamStart = millis();
  stopReason = STOP_NONE;
  jamStep = 1;
  jamSteps = hold ? 0 : settings.jamCycles;
  // Always start from neutral, longer if the burrs may still be spinning
  jamLeadIn = true;
  jamLeadInMs = fromGrind ? JAM_LEADIN_MS : JAM_PAUSE_MS;
  enter(PH_JAM_PAUSE);
}

static void finishJam(StopReason reason) {
  const bool backToPause = jamFromPause;
  jam = jamHold = jamFromPause = jamLeadIn = false;
  cutToNeutral();
  if (backToPause) {
    ph = PH_PAUSED;          // the grind waits for resume or stop
  } else {
    ph = PH_IDLE;
    stopReason = reason;
    lastGrind = false;
  }
}

void motor::endJamClear() {
  if (jam) finishJam(STOP_DONE);
}

static bool purging() { return ph == PH_PURGE_WAIT || ph == PH_PURGE; }

static void stopAll(StopReason reason, bool soft) {
  if (ph == PH_ARMING) return;          // already at neutral, keep arming
  const bool wasBusy = (ph != PH_IDLE);
  if (wasBusy) lastGrind = grinding() || ph == PH_PAUSED || purging() || (jam && jamFromPause);
  ph = PH_IDLE;
  jam = jamHold = jamFromPause = jamLeadIn = false;
  if (soft) beginCoast();               // then neutral: the ESC brakes
  else cutToNeutral();
  if (wasBusy) stopReason = reason;
}

// A grind (or a paused one still ramping out, or its purge) stops softly; jam bursts stop sharply
void motor::stop(StopReason reason) { stopAll(reason, grinding() || ph == PH_PAUSED || ph == PH_IDLE || purging()); }

// A timed or profile run has reached its end: purge if that's switched on, then stop
static void finishGrind() {
  if (settings.purge == PURGE_FORWARD) {
    enter(PH_PURGE);                    // straight on up to full power
  } else if (settings.purge == PURGE_REVERSE) {
    beginCoast();                       // ramp out and pause at neutral before reversing
    enter(PH_PURGE_WAIT);
  } else {
    motor::stop(STOP_DONE);
  }
}
void motor::stopNow(StopReason reason) { stopAll(reason, false); }

void motor::update() {
  const uint32_t now = millis();
  const uint32_t dt = now - lastUpdate;
  lastUpdate = now;
  const uint32_t inPhase = now - phaseStart;
  if (out != 0.0f) counters.motorMs += dt;   // runtime counter: time the motor was driven

  // 1. Advance the sequence
  switch (ph) {
    case PH_ARMING:
      if (now - armStart >= ESC_ARM_MS) ph = PH_IDLE;
      break;

    case PH_RUN: {
      uint32_t el = now - runStart;
      if (mode == MODE_TIMED && el >= (uint32_t)settings.timedDs * 100) finishGrind();
      else if (mode == MODE_MANUAL && el >= (uint32_t)settings.autoStopS * 1000) stop(STOP_AUTO);
      break;
    }

    case PH_PROFILE:
      if (!profileAdvance(now - runStart)) finishGrind();
      else profPct = profileSpeedAt(now - runStart);
      break;

    case PH_PURGE_WAIT:
      if (inPhase >= (uint32_t)(SOFT_STOP_MS + JAM_PAUSE_MS)) enter(PH_PURGE);
      break;

    case PH_PURGE:
      if (inPhase >= (uint32_t)settings.purgeDs * 100) stop(STOP_DONE);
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
        } else if (!jamHold && jamStep >= jamSteps) {
          finishJam(STOP_DONE);
        } else {
          jamStep++;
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
    case PH_RUN:      target = speedFrac(settings.speedPct); rampMs = settings.rampDs * 100.0f; break;
    case PH_PROFILE:  target = speedFrac(profPct); rampMs = settings.rampDs * 100.0f; break;
    case PH_PURGE:    target = (settings.purge == PURGE_REVERSE ? -1.0f : 1.0f) * capFrac(100); break;
    case PH_JAM_FWD:  target = capFrac(settings.jamPowerPct); break;
    case PH_JAM_REV:  target = -capFrac(settings.jamPowerPct); break;
    default:          target = 0.0f; break;
  }

  // 3. Slew: ramp up gently, slow down immediately, and always pass through
  //    neutral on a direction change. A soft stop ramps out until something
  //    asks for output again.
  if (coasting && target == 0.0f) {
    const float d = coastPerMs * dt;
    out = (fabsf(out) <= d) ? 0.0f : (out > 0 ? out - d : out + d);
    if (out == 0.0f) coasting = false;
    writeUs(fracToUs(out));
    return;
  }
  coasting = false;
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
bool motor::isPurging()        { return purging(); }
bool motor::lastStopWasGrind() { return lastGrind; }
int motor::activeMode()        { return mode; }

uint32_t motor::elapsedMs() {
  if (!busy()) return 0;
  const bool frozen = ph == PH_PAUSED || (jam && jamFromPause);   // a paused grind's clock stops
  return (frozen ? pausedAt : millis()) - runStart;
}
int motor::step()              { return jam ? jamStep : curStep; }
int motor::steps()             { return jam ? jamSteps : totalSteps; }
int motor::stepPct() { return (int)lroundf(profPct); }
int motor::outputPct()         { return (int)lroundf(out * 100.0f); }
int motor::pulseUs()           { return lastUs; }

uint32_t motor::remainingMs() {
  const uint32_t total = (mode == MODE_PROFILE) ? profileTotalMs(runProfile) : (uint32_t)settings.timedDs * 100;
  uint32_t el = elapsedMs();
  return el >= total ? 0 : total - el;
}

StopReason motor::takeStopReason() {
  StopReason r = stopReason;
  stopReason = STOP_NONE;
  return r;
}
