#include "settings.h"
#include <Preferences.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>

Settings settings;
ProfileStore profiles;
Counters counters;

static const char* NVS_NAMESPACE = "grinder";
static const uint16_t SETTINGS_VERSION = 7;   // bump when the struct layouts or defaults change

//                                   field                     title            min   max  step dec unit
const NumField NUM_FIELDS[F_COUNT] = {
  /* F_TIMED        */ { &Settings::timedDs,       "Run time",       5,   600,   1, 1, "s"   },
  /* F_MIN_POWER    */ { &Settings::minPowerPct,   "Min power",      0,    50,   1, 0, "%"   },
  /* F_MAX_POWER    */ { &Settings::maxPowerPct,   "Max power",     10,   100,   1, 0, "%"   },
  /* F_RAMP         */ { &Settings::rampDs,        "Soft start",     0,    30,   1, 1, "s"   },
  /* F_AUTOSTOP     */ { &Settings::autoStopS,     "Auto-stop",     10,   600,   5, 0, "s"   },
  /* F_JAM_POWER    */ { &Settings::jamPowerPct,   "Jam power",     10,   100,   1, 0, "%"   },
  /* F_JAM_REV      */ { &Settings::jamRevDs,      "Reverse time",   1,    30,   1, 1, "s"   },
  /* F_JAM_FWD      */ { &Settings::jamFwdDs,      "Forward time",   1,    30,   1, 1, "s"   },
  /* F_JAM_CYCLES   */ { &Settings::jamCycles,     "Jam cycles",     1,    10,   1, 0, ""    },
  /* F_BRIGHTNESS   */ { &Settings::brightness,    "Brightness",     5,   100,   5, 0, "%"   },
  /* F_ESC_MIN      */ { &Settings::escMinUs,      "Min pulse",    800,  1400,   5, 0, "us"  },
  /* F_ESC_MID      */ { &Settings::escMidUs,      "Neutral",     1400,  1600,   1, 0, "us"  },
  /* F_ESC_MAX      */ { &Settings::escMaxUs,      "Max pulse",   1600,  2200,   5, 0, "us"  },
  /* F_ESC_DEADBAND */ { &Settings::escDeadbandUs, "Deadband",       0,   100,   1, 0, "us"  },
  /* F_PURGE_TIME   */ { &Settings::purgeDs,       "Purge time",     1,    30,   1, 1, "s"   },
};
const NumField STEP_PCT_FIELD  = { nullptr, "Step speed", 0, 100, 1, 0, "%" };
const NumField STEP_TIME_FIELD = { nullptr, "Step time",  0, 600, 1, 1, "s" };
static constexpr int STEP_MAX_DS = 600;           // 60 s per step
static constexpr ProfileStep NEW_STEP = { 50, 100 };   // a new profile's first step: 50% for 10 s

static void setDefaults() {
  settings.mode          = MODE_MANUAL;
  settings.speedPct      = 60;
  settings.timedDs       = 100;   // 10.0 s
  settings.minPowerPct   = 15;
  settings.maxPowerPct   = 100;
  settings.rampDs        = 5;     // 0.5 s soft start
  settings.autoStopS     = 60;
  settings.jamPowerPct   = 100;
  settings.jamReverse    = 1;
  settings.jamRevDs      = 2;     // 0.2 s bursts
  settings.jamFwdDs      = 2;
  settings.jamCycles     = 5;
  settings.accentHue     = 190;   // cyan
  settings.accentSat     = 85;
  settings.brightness    = 80;
  settings.invertDir     = 0;
  settings.extSwitch     = EXT_OFF;
  settings.escMinUs      = 1000;
  settings.escMidUs      = 1500;
  settings.escMaxUs      = 2000;
  settings.escDeadbandUs = 25;
  settings.profilesOn    = 0;
  settings.activeProfile = 0;
  settings.purge         = PURGE_OFF;
  settings.purgeDs       = 5;     // 0.5 s
  settings.smoothSteps   = 0;
  settings.runtimeOn     = 0;
  settings.secret        = 0;
}

// Out of the box there's one profile: 30% 10 s, 50% 5 s, 70% 10 s, 40% 20 s, 100% 3 s
static void setDefaultProfiles() {
  profiles = {};
  profiles.count = 1;
  Profile& p = profiles.list[0];
  p.num = 1;
  p.count = 5;
  const ProfileStep steps[] = { { 30, 100 }, { 50, 50 }, { 70, 100 }, { 40, 200 }, { 100, 30 } };
  for (int i = 0; i < 5; i++) p.steps[i] = steps[i];
}

static int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

void settingsSanitize() {
  for (int i = 0; i < F_COUNT; i++) {
    const NumField& f = NUM_FIELDS[i];
    int& v = settings.*(f.field);
    v = clampInt(v, f.min, f.max);
  }
  settings.mode       = clampInt(settings.mode, 0, MODE_COUNT - 1);
  settings.extSwitch  = clampInt(settings.extSwitch, 0, EXT_COUNT - 1);
  settings.speedPct   = clampInt(settings.speedPct, 0, 100);
  settings.accentHue  = clampInt(settings.accentHue, 0, 359);
  settings.accentSat  = clampInt(settings.accentSat, 0, 100);
  settings.jamReverse = settings.jamReverse ? 1 : 0;
  settings.invertDir  = settings.invertDir ? 1 : 0;
  settings.profilesOn = settings.profilesOn ? 1 : 0;
  settings.purge      = clampInt(settings.purge, 0, PURGE_COUNT - 1);
  settings.smoothSteps = settings.smoothSteps ? 1 : 0;
  settings.runtimeOn  = settings.runtimeOn ? 1 : 0;
  settings.secret     = settings.secret ? 1 : 0;
  settings.activeProfile = clampInt(settings.activeProfile, 0, profiles.count - 1);
  if (settings.mode >= modeCount()) settings.mode = MODE_MANUAL;   // Profile needs profiles on
}

static bool numTaken(int num, int except) {
  for (int i = 0; i < profiles.count; i++)
    if (i != except && profiles.list[i].num == num) return true;
  return false;
}

void profilesSanitize() {
  if (profiles.count < 1 || profiles.count > MAX_PROFILES) setDefaultProfiles();
  for (int i = 0; i < profiles.count; i++) {
    Profile& p = profiles.list[i];
    p.count = clampInt(p.count, 1, MAX_STEPS);
    for (int s = 0; s < MAX_STEPS; s++) {
      if (s < p.count) {
        p.steps[s].pct = clampInt(p.steps[s].pct, 0, 100);
        p.steps[s].ds = clampInt(p.steps[s].ds, 1, STEP_MAX_DS);
      } else {
        p.steps[s] = {};   // unused slots are kept blank, so saved copies compare equal
      }
    }
    if (p.num < 1 || p.num > 99 || numTaken(p.num, i)) {
      p.num = 1;
      while (numTaken(p.num, i)) p.num++;
    }
  }
  for (int i = profiles.count; i < MAX_PROFILES; i++) profiles.list[i] = {};
}

// The layout saved by v1.2-v1.3 (settings v3 and v4), which had a Pulse mode
struct SettingsV4 {
  int mode, speedPct, timedDs, pulseOnDs, pulseOffDs, pulseCount, minPowerPct, maxPowerPct, rampDs,
      autoStopS, jamPowerPct, jamReverse, jamRevDs, jamFwdDs, jamCycles, accentHue, accentSat,
      brightness, invertDir, extSwitch, escMinUs, escMidUs, escMaxUs, escDeadbandUs;
};

// The layout saved by v1.4 (settings v5): one profile of five fixed steps
struct SettingsV5 {
  int mode, speedPct, timedDs, minPowerPct, maxPowerPct, rampDs, autoStopS, jamPowerPct, jamReverse,
      jamRevDs, jamFwdDs, jamCycles, accentHue, accentSat, brightness, invertDir, extSwitch, escMinUs,
      escMidUs, escMaxUs, escDeadbandUs, experimental;
  int steps[5][2];     // speed, time pairs; time 0 = step not used
};

// Older saves keep everything they have in common with this version
template <typename T>
static void copyCommon(const T& o) {
  settings.speedPct      = o.speedPct;
  settings.timedDs       = o.timedDs;
  settings.minPowerPct   = o.minPowerPct;
  settings.maxPowerPct   = o.maxPowerPct;
  settings.rampDs        = o.rampDs;
  settings.autoStopS     = o.autoStopS;
  settings.jamPowerPct   = o.jamPowerPct;
  settings.jamReverse    = o.jamReverse;
  settings.jamRevDs      = o.jamRevDs;
  settings.jamFwdDs      = o.jamFwdDs;
  settings.jamCycles     = o.jamCycles;
  settings.accentHue     = o.accentHue;
  settings.accentSat     = o.accentSat;
  settings.brightness    = o.brightness;
  settings.invertDir     = o.invertDir;
  settings.extSwitch     = o.extSwitch;
  settings.escMinUs      = o.escMinUs;
  settings.escMidUs      = o.escMidUs;
  settings.escMaxUs      = o.escMaxUs;
  settings.escDeadbandUs = o.escDeadbandUs;
}

// Pulse mode is gone, so a board left in it comes back in Manual
static void migrateV4(const SettingsV4& o, uint16_t ver) {
  copyCommon(o);
  settings.mode = (o.mode == MODE_TIMED) ? MODE_TIMED : MODE_MANUAL;
  // v3 -> v4 changed the jam clear defaults (40% -> 100%, 0.5 s -> 0.2 s bursts,
  // 3 -> 5 cycles). Values still on the old defaults move to the new ones;
  // anything that was changed by hand is kept.
  if (ver == 3) {
    if (settings.jamPowerPct == 40) settings.jamPowerPct = 100;
    if (settings.jamRevDs == 5) settings.jamRevDs = 2;
    if (settings.jamFwdDs == 5) settings.jamFwdDs = 2;
    if (settings.jamCycles == 3) settings.jamCycles = 5;
  }
}

// The five fixed steps become Profile 1 (leaving out unused ones), and the
// experimental switch becomes the Profiles switch
static void migrateV5(const SettingsV5& o) {
  copyCommon(o);
  settings.mode = o.mode;
  settings.profilesOn = o.experimental;
  Profile& p = profiles.list[0];
  int n = 0;
  for (int s = 0; s < 5; s++)
    if (o.steps[s][1] > 0) p.steps[n++] = { o.steps[s][0], o.steps[s][1] };
  if (n) p.count = n;   // otherwise keep the default steps
}

void settingsLoad() {
  setDefaults();
  setDefaultProfiles();
  bool migrated = false;
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, true)) {
    const uint16_t ver = prefs.getUShort("ver", 0);
    const size_t len = prefs.getBytesLength("s");
    // v6 is v7 without the experimental settings on the end: those keep their defaults
    const size_t v6Len = offsetof(Settings, purge);
    if ((ver == SETTINGS_VERSION && len == sizeof(Settings)) || (ver == 6 && len == v6Len)) {
      prefs.getBytes("s", &settings, len);
      if (prefs.getBytesLength("p") == sizeof(ProfileStore)) prefs.getBytes("p", &profiles, sizeof(ProfileStore));
      migrated = ver != SETTINGS_VERSION;
    } else if (ver == 5 && len == sizeof(SettingsV5)) {
      SettingsV5 old;
      prefs.getBytes("s", &old, sizeof old);
      migrateV5(old);
      migrated = true;
    } else if ((ver == 3 || ver == 4) && len == sizeof(SettingsV4)) {
      SettingsV4 old;
      prefs.getBytes("s", &old, sizeof old);
      migrateV4(old, ver);
      migrated = true;
    }
    if (prefs.getBytesLength("c") == sizeof(Counters)) prefs.getBytes("c", &counters, sizeof(Counters));
    prefs.end();
  }
  profilesSanitize();
  settingsSanitize();
  if (migrated) {
    profilesSave();
    settingsSave();
  }
}

void settingsSave() {
  settingsSanitize();
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, false)) {
    prefs.putUShort("ver", SETTINGS_VERSION);
    prefs.putBytes("s", &settings, sizeof(Settings));
    prefs.end();
  }
}

void profilesSave() {
  profilesSanitize();
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, false)) {
    prefs.putBytes("p", &profiles, sizeof(ProfileStore));
    prefs.end();
  }
}

void countersSave() {
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, false)) {
    prefs.putBytes("c", &counters, sizeof(Counters));
    prefs.end();
  }
}

void settingsReset() {
  setDefaults();
  settingsSave();
}

const char* modeName(int mode) {
  switch (mode) {
    case MODE_TIMED:   return "Timed";
    case MODE_PROFILE: return "Profile";
    default:           return "Manual";
  }
}

int modeCount() { return settings.profilesOn ? MODE_COUNT : MODE_PROFILE; }

Profile& activeProfile() { return profiles.list[clampInt(settings.activeProfile, 0, profiles.count - 1)]; }

uint32_t profileTotalMs(const Profile& p) {
  uint32_t ms = 0;
  for (int s = 0; s < p.count; s++) ms += (uint32_t)p.steps[s].ds * 100;
  return ms;
}

void profileName(const Profile& p, char* buf, size_t n) { snprintf(buf, n, "Profile %d", p.num); }

// The new profile takes the lowest free number and its place in number order
int profileAdd() {
  if (profiles.count >= MAX_PROFILES) return -1;
  int num = 1;
  while (numTaken(num, -1)) num++;
  int at = 0;
  while (at < profiles.count && profiles.list[at].num < num) at++;
  for (int i = profiles.count; i > at; i--) profiles.list[i] = profiles.list[i - 1];
  profiles.count++;
  Profile& p = profiles.list[at];
  p = {};
  p.num = num;
  p.count = 1;
  p.steps[0] = NEW_STEP;
  if (settings.activeProfile >= at) settings.activeProfile++;   // it keeps pointing at the same one
  return at;
}

void profileDelete(int i) {
  if (profiles.count <= 1 || i < 0 || i >= profiles.count) return;
  for (int k = i; k < profiles.count - 1; k++) profiles.list[k] = profiles.list[k + 1];
  profiles.count--;
  profiles.list[profiles.count] = {};
  if (settings.activeProfile > i) settings.activeProfile--;
  settings.activeProfile = clampInt(settings.activeProfile, 0, profiles.count - 1);
}

void profileRemoveStep(Profile& p, int s) {
  if (p.count <= 1 || s < 0 || s >= p.count) return;
  for (int k = s; k < p.count - 1; k++) p.steps[k] = p.steps[k + 1];
  p.count--;
  p.steps[p.count] = {};
}

const char* purgeName(int m) {
  switch (m) {
    case PURGE_FORWARD: return "Forward";
    case PURGE_REVERSE: return "Reverse";
    default:            return "Off";
  }
}

const char* extSwitchName(int m) {
  switch (m) {
    case EXT_TOGGLE: return "Toggle";
    case EXT_HOLD:   return "Hold";
    default:         return "Off";
  }
}

uint32_t hsvToRgb(int h, int s, int v) {
  h %= 360;
  if (h < 0) h += 360;
  const float val = v / 100.0f;
  const float c = val * s / 100.0f;
  const float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
  const float m = val - c;
  float r, g, b;
  switch (h / 60) {
    case 0:  r = c; g = x; b = 0; break;
    case 1:  r = x; g = c; b = 0; break;
    case 2:  r = 0; g = c; b = x; break;
    case 3:  r = 0; g = x; b = c; break;
    case 4:  r = x; g = 0; b = c; break;
    default: r = c; g = 0; b = x; break;
  }
  auto to8 = [](float f) { return (uint32_t)clampInt((int)lroundf(f * 255.0f), 0, 255); };
  return (to8(r + m) << 16) | (to8(g + m) << 8) | to8(b + m);
}

uint32_t accentRgb() { return hsvToRgb(settings.accentHue, settings.accentSat, 100); }
