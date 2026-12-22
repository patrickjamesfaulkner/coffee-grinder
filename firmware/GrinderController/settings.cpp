#include "settings.h"
#include <Preferences.h>
#include <math.h>

Settings settings;

static const char* NVS_NAMESPACE = "grinder";
static const uint16_t SETTINGS_VERSION = 5;   // bump when the struct layout or defaults change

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
  // Profile steps. Step 1 always has a time, so a profile is never empty.
  /* F_STEP1_PCT    */ { &Settings::step1Pct,      "Step 1 speed",   0,   100,   1, 0, "%"   },
  /* F_STEP1_TIME   */ { &Settings::step1Ds,       "Step 1 time",    1,   600,   1, 1, "s"   },
  /* F_STEP2_PCT    */ { &Settings::step2Pct,      "Step 2 speed",   0,   100,   1, 0, "%"   },
  /* F_STEP2_TIME   */ { &Settings::step2Ds,       "Step 2 time",    0,   600,   1, 1, "s"   },
  /* F_STEP3_PCT    */ { &Settings::step3Pct,      "Step 3 speed",   0,   100,   1, 0, "%"   },
  /* F_STEP3_TIME   */ { &Settings::step3Ds,       "Step 3 time",    0,   600,   1, 1, "s"   },
  /* F_STEP4_PCT    */ { &Settings::step4Pct,      "Step 4 speed",   0,   100,   1, 0, "%"   },
  /* F_STEP4_TIME   */ { &Settings::step4Ds,       "Step 4 time",    0,   600,   1, 1, "s"   },
  /* F_STEP5_PCT    */ { &Settings::step5Pct,      "Step 5 speed",   0,   100,   1, 0, "%"   },
  /* F_STEP5_TIME   */ { &Settings::step5Ds,       "Step 5 time",    0,   600,   1, 1, "s"   },
};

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
  settings.experimental  = 0;
  settings.step1Pct = 30;  settings.step1Ds = 100;   // 30% for 10 s
  settings.step2Pct = 50;  settings.step2Ds = 50;    // 50% for 5 s
  settings.step3Pct = 70;  settings.step3Ds = 100;   // 70% for 10 s
  settings.step4Pct = 40;  settings.step4Ds = 200;   // 40% for 20 s
  settings.step5Pct = 100; settings.step5Ds = 30;    // 100% for 3 s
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
  settings.experimental = settings.experimental ? 1 : 0;
  if (settings.mode >= modeCount()) settings.mode = MODE_MANUAL;   // Profile needs experimental on
}

// The layout saved by v1.2-v1.3 (settings v3 and v4), which had a Pulse mode
struct SettingsV4 {
  int mode, speedPct, timedDs, pulseOnDs, pulseOffDs, pulseCount, minPowerPct, maxPowerPct, rampDs,
      autoStopS, jamPowerPct, jamReverse, jamRevDs, jamFwdDs, jamCycles, accentHue, accentSat,
      brightness, invertDir, extSwitch, escMinUs, escMidUs, escMaxUs, escDeadbandUs;
};

// Older saves keep everything they have in common with this version. Pulse
// mode is gone, so a board left in it comes back in Manual.
static void migrateV4(const SettingsV4& o, uint16_t ver) {
  settings.mode          = (o.mode == MODE_TIMED) ? MODE_TIMED : MODE_MANUAL;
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

void settingsLoad() {
  setDefaults();
  bool migrated = false;
  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, true)) {
    const uint16_t ver = prefs.getUShort("ver", 0);
    const size_t len = prefs.getBytesLength("s");
    if (ver == SETTINGS_VERSION && len == sizeof(Settings)) {
      prefs.getBytes("s", &settings, sizeof(Settings));
    } else if ((ver == 3 || ver == 4) && len == sizeof(SettingsV4)) {
      SettingsV4 old;
      prefs.getBytes("s", &old, sizeof old);
      migrateV4(old, ver);
      migrated = true;
    }
    prefs.end();
  }
  settingsSanitize();
  if (migrated) settingsSave();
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

int modeCount() { return settings.experimental ? MODE_COUNT : MODE_PROFILE; }

int profilePct(int i) { return settings.*(NUM_FIELDS[stepPctField(i)].field); }
int profileDs(int i) { return settings.*(NUM_FIELDS[stepTimeField(i)].field); }

int profileStepCount() {
  int n = 0;
  for (int i = 0; i < PROFILE_STEPS; i++) n += profileDs(i) > 0;
  return n;
}

uint32_t profileTotalMs() {
  uint32_t ms = 0;
  for (int i = 0; i < PROFILE_STEPS; i++) ms += (uint32_t)profileDs(i) * 100;
  return ms;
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
