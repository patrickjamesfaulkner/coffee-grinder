// Persistent settings (stored in flash via Preferences/NVS)
#pragma once
#include <stdint.h>

enum RunMode { MODE_MANUAL = 0, MODE_TIMED, MODE_PULSE, MODE_COUNT };
enum ExtSwitchMode { EXT_OFF = 0, EXT_TOGGLE, EXT_HOLD, EXT_COUNT };

struct Settings {
  int mode;           // RunMode
  int speedPct;       // dial setting, 0-100
  int timedDs;        // timed run length, tenths of a second
  int pulseOnDs;      // pulse on time, tenths of a second
  int pulseOffDs;     // pulse off time, tenths of a second
  int pulseCount;     // pulses per run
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
};

// Numeric settings that the UI edits with the generic number editor.
enum FieldId {
  F_TIMED, F_PULSE_ON, F_PULSE_OFF, F_PULSE_COUNT,
  F_MIN_POWER, F_MAX_POWER, F_RAMP, F_AUTOSTOP,
  F_JAM_POWER, F_JAM_REV, F_JAM_FWD, F_JAM_CYCLES,
  F_BRIGHTNESS,
  F_ESC_MIN, F_ESC_MID, F_ESC_MAX, F_ESC_DEADBAND,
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
const char* extSwitchName(int m);
uint32_t accentRgb();
uint32_t hsvToRgb(int h, int s, int v);   // h 0-359, s/v 0-100 -> 0xRRGGBB
