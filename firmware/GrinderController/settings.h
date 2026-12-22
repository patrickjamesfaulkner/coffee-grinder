// Persistent settings (stored in flash via Preferences/NVS)
#pragma once
#include <stdint.h>

// Profile is an experimental mode: only offered while settings.experimental is on
enum RunMode { MODE_MANUAL = 0, MODE_TIMED, MODE_PROFILE, MODE_COUNT };
enum ExtSwitchMode { EXT_OFF = 0, EXT_TOGGLE, EXT_HOLD, EXT_COUNT };

static constexpr int PROFILE_STEPS = 5;

struct Settings {
  int mode;           // RunMode
  int speedPct;       // dial setting, 0-100
  int timedDs;        // timed run length, tenths of a second
  int minPowerPct;    // output at 1% on the dial (gets the motor turning)
  int maxPowerPct;    // output at 100% on the dial, and a cap on everything
  int rampDs;         // soft start time, tenths of a second
  int autoStopS;      // manual mode safety cut-off, seconds
  int jamPowerPct;    // jam clear output
  int jamReverse;     // 1 = reverse then forward, 0 = forward kicks only
  int jamRevDs;       // reverse burst, tenths of a second
  int jamFwdDs;       // forward burst, tenths of a second
  int jamCycles;      // number of reverse/forward cycles
  int accentHue;      // accent colour hue, 0-359
  int accentSat;      // accent colour saturation, 0-100 (0 = white)
  int brightness;     // backlight, percent
  int invertDir;      // 1 = swap motor direction
  int extSwitch;      // ExtSwitchMode
  int escMinUs;       // full reverse pulse width
  int escMidUs;       // neutral pulse width
  int escMaxUs;       // full forward pulse width
  int escDeadbandUs;  // offset from neutral where the motor starts to turn
  int experimental;   // 1 = experimental options (the Profile mode) are switched on
  // Grind profile: up to five steps run in order, each a dial speed for a time.
  // A step with no time is skipped. Speeds map onto Min..Max power like the dial.
  int step1Pct, step1Ds;
  int step2Pct, step2Ds;
  int step3Pct, step3Ds;
  int step4Pct, step4Ds;
  int step5Pct, step5Ds;
};

// Numeric settings that the UI edits with the generic number editor.
enum FieldId {
  F_TIMED,
  F_MIN_POWER, F_MAX_POWER, F_RAMP, F_AUTOSTOP,
  F_JAM_POWER, F_JAM_REV, F_JAM_FWD, F_JAM_CYCLES,
  F_BRIGHTNESS,
  F_ESC_MIN, F_ESC_MID, F_ESC_MAX, F_ESC_DEADBAND,
  F_STEP1_PCT, F_STEP1_TIME, F_STEP2_PCT, F_STEP2_TIME, F_STEP3_PCT, F_STEP3_TIME,
  F_STEP4_PCT, F_STEP4_TIME, F_STEP5_PCT, F_STEP5_TIME,
  F_COUNT
};

struct NumField {
  int Settings::*field;
  const char* title;
  int min, max, step;
  uint8_t decimals;   // 1 = value is stored in tenths
  const char* unit;
};

extern Settings settings;
extern const NumField NUM_FIELDS[F_COUNT];

void settingsLoad();
void settingsSave();
void settingsReset();
void settingsSanitize();
const char* modeName(int mode);
int modeCount();                          // modes on offer: Manual and Timed, plus Profile when experimental
inline int stepPctField(int i) { return F_STEP1_PCT + 2 * i; }    // profile step i (0-based)
inline int stepTimeField(int i) { return F_STEP1_TIME + 2 * i; }
int profilePct(int i);
int profileDs(int i);                     // 0 = step not used
int profileStepCount();                   // steps that have a time
uint32_t profileTotalMs();
const char* extSwitchName(int m);
uint32_t accentRgb();
uint32_t hsvToRgb(int h, int s, int v);   // h 0-359, s/v 0-100 -> 0xRRGGBB
