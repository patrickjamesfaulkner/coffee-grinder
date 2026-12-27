// Persistent settings and grind profiles (stored in flash via Preferences/NVS)
#pragma once
#include <stddef.h>
#include <stdint.h>

// Profile is an experimental mode: only offered while settings.profilesOn is set
enum RunMode { MODE_MANUAL = 0, MODE_TIMED, MODE_PROFILE, MODE_COUNT };
enum ExtSwitchMode { EXT_OFF = 0, EXT_TOGGLE, EXT_HOLD, EXT_COUNT };
enum PurgeMode { PURGE_OFF = 0, PURGE_FORWARD, PURGE_REVERSE, PURGE_COUNT };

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
  int profilesOn;     // experimental: grind profiles switched on
  int activeProfile;  // the profile Profile mode runs (index into profiles.list)
  // Experimental (added in settings v7)
  int purge;          // PurgeMode: a full-power burst after a timed or profile run finishes
  int purgeDs;        // purge burst, tenths of a second
  int smoothSteps;    // 1 = profiles glide from each step's speed to the next
  int runtimeOn;      // 1 = show the runtime counter (it always counts)
  int secret;         // 1 = the secret feature
};

// Runtime counter: kept apart from the settings so a reset doesn't clear it
struct Counters {
  uint32_t motorMs;   // time the motor has been driven
  uint32_t grinds;    // grinds started
};

// Grind profiles: each runs its steps in turn, a speed for a time. Speeds use
// the dial's scale (Min..Max power). They're saved apart from the settings, which
// are written every time the dial moves.
static constexpr int MAX_PROFILES = 8;
static constexpr int MAX_STEPS = 10;
struct ProfileStep {
  int pct;            // 0-100% (0 rests the motor for the step)
  int ds;             // tenths of a second, always > 0
};
struct Profile {
  int num;            // shown as "Profile <num>"
  int count;          // steps in use, 1..MAX_STEPS
  ProfileStep steps[MAX_STEPS];
};
struct ProfileStore {
  int count;          // profiles in use, 1..MAX_PROFILES, sorted by num
  Profile list[MAX_PROFILES];
};

// Numeric settings that the UI edits with the generic number editor.
enum FieldId {
  F_TIMED,
  F_MIN_POWER, F_MAX_POWER, F_RAMP, F_AUTOSTOP,
  F_JAM_POWER, F_JAM_REV, F_JAM_FWD, F_JAM_CYCLES,
  F_BRIGHTNESS,
  F_ESC_MIN, F_ESC_MID, F_ESC_MAX, F_ESC_DEADBAND,
  F_PURGE_TIME,
  F_COUNT
};

struct NumField {
  int Settings::*field;   // nullptr for values that don't live in Settings
  const char* title;
  int min, max, step;
  uint8_t decimals;   // 1 = value is stored in tenths
  const char* unit;
};

extern Settings settings;
extern const NumField NUM_FIELDS[F_COUNT];
extern const NumField STEP_PCT_FIELD;    // a profile step's speed
extern const NumField STEP_TIME_FIELD;   // a profile step's time (0 in the editor removes the step)

extern ProfileStore profiles;
extern Counters counters;

void settingsLoad();          // settings and profiles
void settingsSave();
void settingsReset();         // settings only: profiles are kept
void settingsSanitize();
void profilesSave();
void profilesSanitize();
void countersSave();
const char* modeName(int mode);
int modeCount();                          // modes on offer: Manual and Timed, plus Profile when profiles are on
Profile& activeProfile();
uint32_t profileTotalMs(const Profile& p);
void profileName(const Profile& p, char* buf, size_t n);
int profileAdd();             // new profile with one step: its index, or -1 when full
void profileDelete(int i);    // the last profile can't be deleted
void profileRemoveStep(Profile& p, int s);   // the last step can't be removed
const char* extSwitchName(int m);
const char* purgeName(int m);
uint32_t accentRgb();
uint32_t hsvToRgb(int h, int s, int v);   // h 0-359, s/v 0-100 -> 0xRRGGBB
