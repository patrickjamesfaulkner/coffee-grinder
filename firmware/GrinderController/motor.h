// Motor control: drives the ESC with RC PWM and runs the grind sequences.
#pragma once
#include <stdint.h>

enum MotorPhase {
  PH_ARMING,      // power-up: holding neutral so the ESC arms
  PH_IDLE,
  PH_RUN,         // manual or timed run
  PH_PROFILE,     // grind profile: the steps' speeds in turn
  PH_JAM_REV,
  PH_JAM_FWD,
  PH_JAM_PAUSE,
  PH_PAUSED,      // a grind on hold: neutral, its timer frozen
  PH_PURGE_WAIT,  // grind finished: ramping out and pausing at neutral before a reverse purge
  PH_PURGE,       // grind finished: the purge burst
};

// STOP_HARD: the BOOT/PWR buttons
enum StopReason { STOP_NONE, STOP_USER, STOP_DONE, STOP_AUTO, STOP_HARD };

namespace motor {
  void begin();
  void update();            // call every loop

  void start();             // start a run in the current mode (ignored unless idle)
  void pause();             // hold a running grind (ignored otherwise)
  void resume();            // carry on from where it was paused

  // Jam clearing. hold = keep cycling until endJamHold() (the button is let go),
  // otherwise run the set number of cycles. Started during a grind, it pauses
  // the grind first and leaves it paused afterwards.
  void startJamClear(bool hold = false);
  void endJamClear();       // stop clearing now (a grind underneath stays paused)

  // Stops everything, including a paused run. A grind ramps out over SOFT_STOP_MS
  // (as do pausing and a run finishing); jam clearing stops straight away.
  void stop(StopReason reason = STOP_USER);
  void stopNow(StopReason reason = STOP_HARD);   // straight to neutral: the hardware stop buttons

  MotorPhase phase();
  bool armed();
  bool busy();              // running anything, or a run on pause
  bool isPaused();          // a grind on hold (not while jam clearing)
  bool isJamClear();
  bool isJamHold();
  bool isPurging();         // the purge burst after a grind (or the pause before it)
  bool lastStopWasGrind();  // the last stop ended a grind (not a jam clear on its own)
  int activeMode();         // RunMode of the current/last run

  uint32_t elapsedMs();     // since start
  uint32_t remainingMs();   // timed and profile runs
  int step();               // current profile step or jam cycle, 1-based
  int steps();              // profile steps or jam cycles in this run (0 while held)
  int stepPct();            // speed of the profile running or paused (gliding with smooth steps)

  int outputPct();          // actual signed output, -100..100
  int pulseUs();            // pulse width currently sent to the ESC
  StopReason takeStopReason();  // returns the last stop reason once, then STOP_NONE
}
