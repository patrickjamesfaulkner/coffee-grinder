// Automated touch tests for the grinder UI. Build and run with: make -C tests
// Each test runs in a forked child with a fresh LVGL/UI/motor state and fake time.
// The suite is built once per board (-DBOARD_2424S012 / -DBOARD_AMOLED_175). Tests
// are written in 240 px design units; the harness scales touches and label
// positions to the board's real screen size.
//   simtest            run all tests (plus MONKEY_SEEDS random runs of MONKEY_ACTIONS each)
//   simtest <name>     run one test
#include <lvgl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <Preferences.h>
#include "config.h"
#include "display.h"
#include "motor.h"
#include "settings.h"
#include "ui.h"

// ---------------------------------------------------------------------------
// Stubs
// ---------------------------------------------------------------------------
static uint32_t fakeMs = 0;
uint32_t millis() { return fakeMs; }
bool ledcAttachChannel(uint8_t, uint32_t, uint8_t, uint8_t) { return true; }
bool ledcWrite(uint8_t, uint32_t) { return true; }
static int lastBrightness = -1;
static bool screenAsleep = false;
void displaySetBrightness(int pct) { lastBrightness = pct; }
void displaySleep(bool sleep) { screenAsleep = sleep; }
bool displayPwrKey() { return false; }
void displayBegin() {}

static uint32_t drawBuf[LCD_W * 40 / 2];
static void flushCb(lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); }

static int tx = 0, ty = 0;
static bool tdown = false;
static constexpr int toScreen(int v) { return v * LCD_W / 240; }   // design units -> screen pixels
static constexpr int toDesign(int v) { return v * 240 / LCD_W; }
static void touchCb(lv_indev_t*, lv_indev_data_t* d) {
  d->point.x = toScreen(tx);
  d->point.y = toScreen(ty);
  d->state = tdown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// ---------------------------------------------------------------------------
// Test helpers
// ---------------------------------------------------------------------------
static int fails = 0;
#define CHECK(c, ...)                                         \
  do {                                                        \
    if (!(c)) {                                               \
      fails++;                                                \
      printf("    FAIL line %d: ", __LINE__);                 \
      printf(__VA_ARGS__);                                    \
      printf("\n");                                           \
    }                                                         \
  } while (0)

static std::function<void()> stepHook;
static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 5) {
    fakeMs += 5;
    motor::update();
    lv_timer_handler();
    if (stepHook) stepHook();
  }
}

static void press(int x, int y) { tx = x; ty = y; tdown = true; step(40); }
static void moveTo(int x, int y, int steps = 8, int msPer = 20) {
  const int x0 = tx, y0 = ty;
  for (int i = 1; i <= steps; i++) {
    tx = x0 + (x - x0) * i / steps;
    ty = y0 + (y - y0) * i / steps;
    step(msPer);
  }
}
static void release() { tdown = false; step(300); }
static void tap(int x, int y, int holdMs = 80) { tx = x; ty = y; tdown = true; step(holdMs); release(); }
static void drag(int x1, int y1, int x2, int y2, int steps = 12, int msPer = 20) {
  press(x1, y1);
  moveTo(x2, y2, steps, msPer);
  step(40);
  release();
  step(600);
}
static void pt(float r, float deg, int* x, int* y) {   // screen polar -> xy
  *x = 120 + (int)lroundf(r * cosf(deg * (float)M_PI / 180));
  *y = 120 + (int)lroundf(r * sinf(deg * (float)M_PI / 180));
}
// Drag along a circle from angle a0 to a1 (screen degrees, can exceed 360)
static void arcDrag(float r, float a0, float a1, int steps, std::function<void()> each = nullptr, int holdMs = 0) {
  int x, y;
  pt(r, a0, &x, &y);
  press(x, y);
  step(holdMs);
  for (int i = 1; i <= steps; i++) {
    pt(r, a0 + (a1 - a0) * i / steps, &x, &y);
    tx = x; ty = y;
    step(20);
    if (each) each();
  }
  release();
}

struct Lbl { std::string text; int cx, cy; lv_obj_t* obj; };
static void collect(lv_obj_t* o, std::vector<Lbl>& out) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (lv_obj_check_type(o, &lv_label_class)) {
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    out.push_back({ lv_label_get_text(o), toDesign((a.x1 + a.x2) / 2), toDesign((a.y1 + a.y2) / 2), o });
  }
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) collect(lv_obj_get_child(o, i), out);
}
static std::vector<Lbl> labels() {
  std::vector<Lbl> v;
  lv_obj_update_layout(lv_screen_active());
  collect(lv_screen_active(), v);
  return v;
}
static bool has(const char* t) {
  for (auto& l : labels()) if (l.text == t) return true;
  return false;
}
static std::string screen() {
  if (has(LV_SYMBOL_SETTINGS) || has(LV_SYMBOL_REFRESH)) return "home";   // gear hides while running; jam button doesn't
  if (has("ACCENT")) return "accent";
  if (has(LV_SYMBOL_MINUS)) return "editor";
  if (has("Reset all settings\nto defaults?")) return "confirm";
  if (has("MODE") || has("START SWITCH")) return "choice";
  if (has("Grind") && has("System")) return "settings";      // group list
  if (has(LV_SYMBOL_LEFT "  Back")) return "page";            // a settings page
  return "?";
}
static bool findText(const char* t, Lbl* out) {
  for (auto& l : labels()) if (l.text == t) { *out = l; return true; }
  return false;
}
static bool tapText(const char* t) {
  Lbl l;
  if (!findText(t, &l)) { printf("    (tapText: '%s' not on screen)\n", t); return false; }
  const float d = hypotf(l.cx - 120.0f, l.cy - 120.0f);
  if (d > 112) { printf("    (tapText: '%s' is off the glass)\n", t); return false; }
  tap(l.cx, l.cy);
  return true;
}
// Scroll the settings list until a row label is near the centre
static bool scrollTo(const char* t) {
  for (int i = 0; i < 25; i++) {
    Lbl l;
    if (!findText(t, &l)) return false;
    const int dy = l.cy - 120;
    if (abs(dy) <= 25) return true;
    const int d = dy > 0 ? -std::min(dy, 90) : std::min(-dy, 90);
    drag(200, 120 - d / 2, 200, 120 + d / 2, 20, 30);   // slow drag on the right edge: no fling
  }
  return false;
}
static void armed() { step(3300); }
static bool openSettings() { tapText(LV_SYMBOL_SETTINGS); return screen() == "settings"; }

// Home screen positions
static const int START_X = 120, START_Y = 208;
static const int GEAR_X = 178, GEAR_Y = 200;
static const int STOP_X = GEAR_X, STOP_Y = GEAR_Y;          // stop replaces the gear while running
static const int JAM_X = 240 - GEAR_X, JAM_Y = GEAR_Y;      // jam button mirrors the gear
static const int PILL_Y = 58, TIME_Y = 102;
// Dial: 240 degrees from 150 (0%) clockwise to 390 (100%), gap at the bottom
static const float DIAL0 = 150, DIAL100 = 390;

static const char* groupOf(const char* row) {
  static const char* map[][2] = {
    { "Mode", "Grind" }, { "Run time", "Grind" },
    { "Experimental", "Experimental" }, { "Step 1", "Experimental" }, { "Step 2", "Experimental" },
    { "Step 3", "Experimental" }, { "Step 4", "Experimental" }, { "Step 5", "Experimental" },
    { "Reverse motor", "Motor" }, { "Min power", "Motor" }, { "Max power", "Motor" }, { "Soft start", "Motor" },
    { "Auto-stop", "Motor" }, { "Start switch", "Motor" },
    { LV_SYMBOL_REFRESH "  Clear jam now", "Jam clear" }, { "Jam power", "Jam clear" }, { "Jam reverse", "Jam clear" },
    { "Reverse time", "Jam clear" }, { "Forward time", "Jam clear" }, { "Jam cycles", "Jam clear" },
    { "Accent", "Display" }, { "Brightness", "Display" },
    { "Min pulse", "ESC signal" }, { "Neutral", "ESC signal" }, { "Max pulse", "ESC signal" }, { "Deadband", "ESC signal" },
    { "Reset settings", "System" },
  };
  for (auto& m : map) if (!strcmp(m[0], row)) return m[1];
  return nullptr;
}
static std::string upper(const char* t) { std::string r(t); for (auto& c : r) c = toupper((unsigned char)c); return r; }
static bool gotoGroupList() {
  for (int i = 0; i < 5; i++) {
    const std::string sc = screen();
    if (sc == "settings") return true;
    if (sc == "home") { if (motor::busy() || !openSettings()) return false; continue; }
    drag(40, 120, 200, 120);   // swipe right = back
  }
  return screen() == "settings";
}
static bool openGroup(const char* g) {
  if (screen() == "page" && has(upper(g).c_str())) return true;
  if (!gotoGroupList()) return false;
  return scrollTo(g) && tapText(g) && screen() == "page";
}
static bool showRow(const char* row) {   // open the row's page and centre the row
  const char* g = groupOf(row);
  if (!g || !openGroup(g)) { printf("    (can't reach the page for '%s')\n", row); return false; }
  return scrollTo(row);
}
static bool openRow(const char* row) { return showRow(row) && tapText(row); }

// Dial % -> output %, as motor.cpp maps it (default Min 15%, Max 100%)
static int dialOut(int pct) {
  if (pct <= 0) return 0;
  const float hi = settings.maxPowerPct, lo = std::min((float)settings.minPowerPct, hi);
  return (int)lroundf(lo + (hi - lo) * (pct - 1) / 99.0f);
}
// Switch experimental options on through the menu and pick the Profile mode
static bool enableProfile() {
  if (!openRow("Experimental")) return false;
  if (!settings.experimental) return false;
  if (!openRow("Mode") || !tapText("Profile")) return false;
  return settings.mode == MODE_PROFILE;
}


// ---------------------------------------------------------------------------
// Monkey test: random touches everywhere, invariants checked every 5 ms
// ---------------------------------------------------------------------------
static uint32_t rng = 1;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static int rr(int lo, int hi) { return lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }
static void rndPoint(int* x, int* y, int rmax = 118) {
  do { *x = rr(0, 239); *y = rr(0, 239); } while (hypotf(*x - 120.0f, *y - 120.0f) > rmax);
}

static void goHomeOrFail(const char* when) {
  for (int i = 0; i < 6 && screen() != "home"; i++) {
    drag(40, 120, 200, 120);   // swipe right = back, on every screen
  }
  CHECK(screen() == "home", "couldn't get home (%s) stuck on %s", when, screen().c_str());
}

static void monkey(uint32_t seed, int actions) {
  rng = seed * 2654435761u + 1;
  armed();
  int lastOut = 0, busyOffHome = 0, tick = 0;
  bool reported = false, wasOff = true;
  uint32_t offSince = 0;
  stepHook = [&] {
    if (reported) return;
    const int out = motor::outputPct();
    if ((out > 0 && lastOut < 0) || (out < 0 && lastOut > 0)) {
      CHECK(false, "seed %u t=%u: direction reversed without neutral (%d -> %d)", seed, fakeMs, lastOut, out); reported = true;
    }
    if (abs(out) > settings.maxPowerPct + 1) {
      CHECK(false, "seed %u t=%u: output %d%% above max power %d%%", seed, fakeMs, out, settings.maxPowerPct); reported = true;
    }
    const int rampStep = 500 / (settings.rampDs * 100 + 1) + 1;   // % per 5 ms the soft start allows
    const bool grind = motor::phase() == PH_RUN || motor::phase() == PH_PROFILE;
    if (grind && settings.rampDs > 0 && out - lastOut > rampStep && lastOut >= 0 && out > 0 &&
        !(lastOut < settings.minPowerPct && out <= settings.minPowerPct + rampStep)) {   // jump to Min power + first step
      CHECK(false, "seed %u t=%u: soft start violated (%d -> %d in 5 ms)", seed, fakeMs, lastOut, out); reported = true;
    }
    const int us = motor::pulseUs();
    if (us < 800 || us > 2200) { CHECK(false, "seed %u: pulse %d us out of range", seed, us); reported = true; }
    if (!motor::armed() && motor::outputPct() != 0) { CHECK(false, "seed %u: output while arming", seed); reported = true; }
    // Paused or stopped: the output may only ramp out, and is at neutral within the soft stop time
    const bool off = motor::isPaused() || !motor::busy();
    if (off && !wasOff) offSince = fakeMs;
    if (off && out != 0 && fakeMs - offSince > SOFT_STOP_MS + 10) {
      CHECK(false, "seed %u t=%u: still %d%% output %u ms after a pause/stop", seed, fakeMs, out, fakeMs - offSince); reported = true;
    }
    if (off && wasOff && abs(out) > abs(lastOut)) {
      CHECK(false, "seed %u t=%u: output rose while paused/stopped (%d -> %d)", seed, fakeMs, lastOut, out); reported = true;
    }
    wasOff = off;
    lastOut = out;
    if (++tick % 20 == 0) {
      busyOffHome = (motor::busy() && screen() != "home") ? busyOffHome + 1 : 0;
      if (busyOffHome >= 3) { CHECK(false, "seed %u t=%u: motor running but screen is %s", seed, fakeMs, screen().c_str()); reported = true; }
      Settings copy = settings;
      settingsSanitize();
      if (memcmp(&copy, &settings, sizeof(Settings)) != 0) { CHECK(false, "seed %u: a setting went out of range", seed); reported = true; }
    }
  };

  std::map<std::string, int> seen;
  int runs = 0, done = 0;
  bool wasBusy = false;
  for (int a = 0; a < actions && !reported; a++, done++) {
    seen[screen()]++;
    if (motor::busy() && !wasBusy) runs++;
    wasBusy = motor::busy();
    const int k = rr(0, 99);
    int x, y, x2, y2;
    if (k < 35) { rndPoint(&x, &y); tap(x, y, rr(30, 200)); }
    else if (k < 55) {
      auto ls = labels();
      std::vector<Lbl> ok;
      for (auto& l : ls) if (hypotf(l.cx - 120.0f, l.cy - 120.0f) < 110) ok.push_back(l);
      if (!ok.empty()) { auto& l = ok[rnd() % ok.size()]; tap(l.cx + rr(-4, 4), l.cy + rr(-3, 3)); }
    }
    else if (k < 70) { rndPoint(&x, &y); rndPoint(&x2, &y2); drag(x, y, x2, y2, rr(3, 20), rr(8, 40)); }
    else if (k < 75) { rndPoint(&x, &y); tap(x, y, rr(600, 3000)); }
    else if (k < 85) { float a0 = rr(0, 360), a1 = a0 + rr(-200, 200); arcDrag(rr(80, 112), a0, a1, rr(5, 30)); }
    else if (k < 90) step(rr(0, 2500));
    else if (k < 94) { if (motor::busy()) motor::stop(); else motor::start(); step(rr(50, 400)); }   // start switch / BOOT
    else if (k < 96) { rndPoint(&x, &y); for (int i = 0; i < 2; i++) { tx = x; ty = y; tdown = true; step(50); tdown = false; step(rr(60, 200)); } }
    else if (k < 98) {   // deep navigation: open any settings row directly
      static const char* rows[] = { "Mode", "Reverse motor", "Run time", "Experimental", "Step 1", "Step 4",
        LV_SYMBOL_REFRESH "  Clear jam now", "Jam power", "Jam reverse", "Reverse time", "Forward time", "Jam cycles",
        "Max power", "Soft start", "Auto-stop", "Start switch", "Accent", "Brightness", "Min pulse", "Neutral",
        "Max pulse", "Deadband", "Reset settings", "Min power" };
      if (!motor::busy()) openRow(rows[rnd() % (sizeof(rows) / sizeof(rows[0]))]);
    }
    else { rndPoint(&x, &y); press(x, y); step(rr(100, 800)); if (motor::busy()) motor::stop(); else motor::start(); step(rr(50, 300)); moveTo(rr(20, 220), rr(20, 220), 6); release(); }

    if (a % 150 == 149 && !reported) {
      if (motor::busy()) motor::stop();
      step(400);
      goHomeOrFail("periodic check");
      CHECK(openSettings(), "seed %u: gear stopped opening settings", seed);
      goHomeOrFail("after settings");
    }
  }
  stepHook = nullptr;
#if LV_USE_STDLIB_MALLOC == LV_STDLIB_BUILTIN
  lv_mem_monitor_t mm;
  lv_mem_monitor(&mm);
  CHECK(mm.max_used < mm.total_size * 3 / 4, "seed %u: LVGL memory peak %u of %u", seed, (unsigned)mm.max_used,
        (unsigned)mm.total_size);
#endif
  printf("    %d actions, %.0f s simulated, %d motor runs, screens:", done, fakeMs / 1000.0, runs);
  for (auto& kv : seen) printf(" %s=%d", kv.first.c_str(), kv.second);
  printf("\n");
}

// The settings layout saved by v1.2-v1.3 (versions 3 and 4), with the old Pulse mode = 2
struct OldSettings {
  int mode, speedPct, timedDs, pulseOnDs, pulseOffDs, pulseCount, minPowerPct, maxPowerPct, rampDs,
      autoStopS, jamPowerPct, jamReverse, jamRevDs, jamFwdDs, jamCycles, accentHue, accentSat,
      brightness, invertDir, extSwitch, escMinUs, escMidUs, escMaxUs, escDeadbandUs;
};
static OldSettings oldDefaults() {
  return { 0, 60, 100, 5, 5, 5, 15, 100, 5, 60, 100, 1, 2, 2, 5, 190, 85, 80, 0, 0, 1000, 1500, 2000, 25 };
}
static void saveOld(uint16_t ver, const OldSettings& s) {
  Preferences p;
  p.begin("grinder", false);
  p.putUShort("ver", ver);
  p.putBytes("s", &s, sizeof s);
  p.end();
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------
struct Test { const char* name; std::function<void()> fn; };
static std::vector<Test> tests = {

  { "arming_blocks_start", [] {
      step(500);
      tap(START_X, START_Y);
      CHECK(!motor::busy(), "start accepted while ESC arming");
      armed();
      tap(START_X, START_Y);
      CHECK(motor::busy(), "start ignored after arming");
  } },

  { "start_pause_resume_stop", [] {
      armed();
      tap(START_X, START_Y);
      CHECK(motor::busy() && !motor::isPaused(), "did not start");
      CHECK(!has(LV_SYMBOL_SETTINGS) && has(LV_SYMBOL_STOP) && has(LV_SYMBOL_PAUSE), "running: expected pause + stop, no gear");
      tap(START_X, START_Y);
      CHECK(motor::isPaused() && has("PAUSED"), "middle button didn't pause");
      CHECK(motor::outputPct() == 0 && motor::pulseUs() == settings.escMidUs, "paused but output %d%%", motor::outputPct());
      tap(START_X, START_Y);
      CHECK(motor::busy() && !motor::isPaused(), "middle button didn't resume");
      tap(STOP_X, STOP_Y);
      CHECK(!motor::busy(), "stop button didn't stop");
      CHECK(has("STOPPED") && has(LV_SYMBOL_SETTINGS), "no STOPPED message or gear not back");
  } },

  { "rapid_start_taps", [] {
      armed();
      for (int i = 0; i < 9; i++) { tx = START_X; ty = START_Y; tdown = true; step(40); tdown = false; step(60); }
      step(300);
      CHECK(motor::busy() && !motor::isPaused(), "9 rapid taps (start, pause, resume...) should leave it running");
      CHECK(screen() == "home", "left home screen");
  } },

  { "slide_off_start_cancels", [] {
      armed();
      press(START_X, START_Y);
      moveTo(40, 150, 10);
      release();
      CHECK(!motor::busy(), "start fired after sliding the finger off the button");
  } },

  { "slide_off_time_readout_cancels", [] {
      armed();
      press(120, TIME_Y);
      moveTo(40, 150, 10);
      release();
      CHECK(screen() == "home", "readout tap fired after sliding off (screen=%s)", screen().c_str());
  } },

  { "blank_taps_do_nothing", [] {
      armed();
      // Collect clickable widgets on home (other than the dial)
      std::vector<lv_area_t> keepOut;
      std::function<void(lv_obj_t*)> scan = [&](lv_obj_t* o) {
        for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
          lv_obj_t* c = lv_obj_get_child(o, i);
          lv_area_t a;
          lv_obj_get_click_area(c, &a);
          const bool fullScreen = lv_area_get_width(&a) >= LCD_W - 10;   // the dial's touch layer
          a.x1 = toDesign(a.x1); a.y1 = toDesign(a.y1); a.x2 = toDesign(a.x2) + 1; a.y2 = toDesign(a.y2) + 1;
          if (lv_obj_has_flag(c, LV_OBJ_FLAG_CLICKABLE) && !fullScreen) {
            a.x1 -= 4; a.y1 -= 4; a.x2 += 4; a.y2 += 4;
            keepOut.push_back(a);
          }
          scan(c);
        }
      };
      scan(lv_screen_active());
      const int speed0 = settings.speedPct, mode0 = settings.mode;
      int tried = 0;
      for (int y = 20; y <= 220; y += 10)
        for (int x = 20; x <= 220; x += 10) {
          if (hypotf(x - 120.0f, y - 120.0f) > 84) continue;   // inside the ring only
          bool skip = false;
          for (auto& a : keepOut) if (x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2) skip = true;
          if (skip) continue;
          tap(x, y);
          tried++;
          if (settings.speedPct != speed0 || motor::busy() || screen() != "home" || settings.mode != mode0) {
            CHECK(false, "blank tap at (%d,%d) changed something (speed %d->%d busy %d screen %s)", x, y, speed0,
                  settings.speedPct, motor::busy(), screen().c_str());
            return;
          }
        }
      CHECK(tried > 40, "too few blank points tested (%d)", tried);
  } },

  { "home_swipes_do_nothing", [] {
      armed();
      const int s0 = settings.speedPct, m0 = settings.mode;
      drag(50, 120, 130, 120);     // right
      drag(190, 120, 110, 120);    // left
      drag(60, 90, 60, 165);       // down (up opens settings: see swipe_up_opens_settings)
      CHECK(settings.speedPct == s0, "speed changed %d -> %d", s0, settings.speedPct);
      CHECK(settings.mode == m0, "mode changed");
      CHECK(!motor::busy(), "motor started");
      CHECK(screen() == "home", "screen=%s", screen().c_str());
  } },

  { "corner_ghost_touches_ignored", [] {
      armed();
      const int s0 = settings.speedPct;
      tap(2, 2); tap(237, 2); tap(2, 237); tap(237, 237);
      CHECK(settings.speedPct == s0, "touch outside the round glass changed speed %d -> %d", s0, settings.speedPct);
  } },

  { "dial_full_sweep", [] {
      armed();
      int last = -1;
      bool mono = true;
      arcDrag(102, DIAL0 + 1, DIAL100 + 5, 60, [&] { if (settings.speedPct < last) mono = false; last = settings.speedPct; }, 500);
      CHECK(settings.speedPct == 100, "sweep ended at %d, expected 100", settings.speedPct);
      CHECK(mono, "speed went backwards during a clockwise sweep");
  } },

  { "dial_gap_cross_up_no_jump", [] {
      armed();
      arcDrag(102, 220, DIAL0 - 4, 20);   // to the 0% end
      const int s0 = settings.speedPct;
      int peak = s0;
      arcDrag(102, DIAL0, DIAL100 - 360, 30, [&] { peak = std::max(peak, settings.speedPct); });   // across the bottom gap
      CHECK(s0 <= 3, "could not reach 0%% end (%d)", s0);
      CHECK(peak < 50, "dial jumped across the bottom gap: %d%% -> peak %d%%", s0, peak);
  } },

  { "dial_gap_cross_while_running", [] {
      armed();
      arcDrag(102, 220, DIAL0 - 4, 20);
      tap(START_X, START_Y);
      int peakOut = 0;
      arcDrag(102, DIAL0, DIAL100 - 360, 30, [&] { peakOut = std::max(peakOut, motor::outputPct()); });
      step(1000);
      peakOut = std::max(peakOut, motor::outputPct());
      CHECK(peakOut < 50, "output jumped to %d%% while dragging across the gap", peakOut);
  } },

  { "dial_tap_on_ring_sets_value", [] {
      armed();
      int x, y;
      pt(102, DIAL0 + DIAL100 / 2 - DIAL0 / 2 + 0, &x, &y);   // halfway round = 50%
      pt(102, (DIAL0 + DIAL100) / 2, &x, &y);
      tap(x, y);
      CHECK(abs(settings.speedPct - 50) <= 1, "tap at the top of the ring gave %d%%, expected 50%%", settings.speedPct);
  } },

  { "dial_gap_cross_down_holds_at_100", [] {
      armed();
      arcDrag(102, 300, DIAL100 + 4, 20);        // to 100%
      CHECK(settings.speedPct == 100, "couldn't reach 100%% (%d)", settings.speedPct);
      int low = 100;
      arcDrag(102, DIAL100 - 360, DIAL0, 30, [&] { low = std::min(low, settings.speedPct); });   // through the gap
      CHECK(low >= 95, "dial dropped to %d%% crossing the gap from the top end", low);
  } },

  { "dial_resumes_when_finger_returns", [] {
      armed();
      arcDrag(102, 220, DIAL0 - 4, 20);          // 0%
      int x, y;
      pt(102, DIAL0, &x, &y);
      press(x, y);
      for (float a = DIAL0; a >= DIAL100 - 360 - 1; a -= 5) { pt(102, a, &x, &y); tx = x; ty = y; step(20); }   // through the gap
      CHECK(settings.speedPct <= 2, "crossed the gap to %d%%", settings.speedPct);
      for (float a = DIAL100; a >= DIAL0 - 2; a -= 5) { pt(102, a, &x, &y); tx = x; ty = y; step(20); }   // back round the ring
      for (float a = DIAL0; a <= DIAL0 + 60; a += 5) { pt(102, a, &x, &y); tx = x; ty = y; step(20); }    // then up again
      release();
      CHECK(settings.speedPct >= 20 && settings.speedPct <= 30, "didn't pick the drag back up near the knob (%d%%)",
            settings.speedPct);
  } },

  { "max_power_is_top_of_dial", [] {
      armed();
      settings.maxPowerPct = 50;
      arcDrag(102, 270, DIAL100 + 5, 30);
      CHECK(settings.speedPct == 100, "dial didn't reach 100%% (%d)", settings.speedPct);
      tap(START_X, START_Y);
      step(1500);
      CHECK(motor::outputPct() == 50, "100%% on the dial gave %d%% output, expected Max power 50%%", motor::outputPct());
  } },

  { "min_power_floor", [] {
      armed();
      arcDrag(102, 220, DIAL0 - 4, 20);          // 0%
      CHECK(settings.speedPct == 0, "couldn't set 0%% (%d)", settings.speedPct);
      tap(START_X, START_Y);
      step(800);
      CHECK(motor::outputPct() == 0 && motor::pulseUs() == settings.escMidUs, "0%% should be off (out %d%%)", motor::outputPct());
      tap(STOP_X, STOP_Y);
      settings.speedPct = 1;
      settings.rampDs = 30;                     // slow 3 s soft start
      tap(START_X, START_Y);
      step(10);
      CHECK(motor::outputPct() >= 15, "start didn't jump straight to Min power (out %d%%)", motor::outputPct());
      step(1500);
      CHECK(motor::outputPct() == 15, "1%% on the dial gave %d%%, expected Min power 15%%", motor::outputPct());
      tap(STOP_X, STOP_Y);
      settings.speedPct = 50;
      tap(START_X, START_Y);
      step(4000);
      CHECK(abs(motor::outputPct() - 57) <= 1, "50%% on the dial gave %d%%, expected ~57%%", motor::outputPct());
  } },

  { "pill_ignored_and_readout_pauses_while_running", [] {
      armed();
      tap(START_X, START_Y);
      const int m0 = settings.mode;
      tap(120, PILL_Y);
      CHECK(settings.mode == m0, "mode changed while running");
      tap(120, TIME_Y);
      CHECK(motor::isPaused(), "tapping the readout while running should pause");
      tap(120, TIME_Y);
      CHECK(motor::isPaused() && screen() == "home", "readout tap while paused should do nothing");
      tap(STOP_X, STOP_Y);
      CHECK(!motor::busy(), "stop from paused failed");
  } },

  { "settings_back_paths", [] {
      armed();
      CHECK(openSettings(), "gear did not open settings");
      drag(40, 120, 200, 120);
      CHECK(screen() == "home", "swipe right did not go home (%s)", screen().c_str());
      CHECK(openSettings(), "gear did not open settings again");
      CHECK(tapText(LV_SYMBOL_LEFT "  Back"), "no Back row");
      CHECK(screen() == "home", "Back did not go home");
  } },

  { "settings_scroll_never_clicks", [] {
      armed();
      openSettings();
      for (int i = 0; i < 8; i++) {
        drag(120, 200, 120 + (i % 2) * 6, 90, 12, 25);
        CHECK(screen() == "settings", "a scroll opened something (%s) on drag %d", screen().c_str(), i);
        if (screen() != "settings") return;
      }
      for (int i = 0; i < 8; i++) drag(120, 60, 120, 190, 12, 25);
      CHECK(screen() == "settings", "a scroll opened something (%s)", screen().c_str());
      CHECK(settings.invertDir == 0 && settings.jamReverse == 1, "a toggle flipped while scrolling");
  } },

  { "row_tap_with_jitter_still_works", [] {
      armed();
      CHECK(showRow("Reverse motor"), "can't find Reverse motor");
      Lbl l;
      findText("Reverse motor", &l);
      press(l.cx, l.cy);
      moveTo(l.cx + 4, l.cy - 3, 2);
      moveTo(l.cx - 3, l.cy + 4, 2);
      release();
      CHECK(settings.invertDir == 1, "tap with small finger jitter didn't toggle");
  } },

  { "swipe_back_from_toggle_row", [] {
      armed();
      showRow("Reverse motor");
      Lbl l;
      findText("Reverse motor", &l);
      drag(l.cx - 50, l.cy, l.cx + 110, l.cy);
      CHECK(screen() == "settings", "swipe from row didn't go back to the group list (%s)", screen().c_str());
      CHECK(settings.invertDir == 0, "swipe toggled Reverse motor");
  } },

  { "forced_home_while_holding_row", [] {
      armed();
      showRow("Reverse motor");
      Lbl l;
      findText("Reverse motor", &l);
      press(l.cx, l.cy);
      step(100);
      motor::start();              // e.g. portafilter switch while a finger is on the screen
      step(200);
      CHECK(screen() == "home", "UI didn't jump home when the motor started");
      release();
      step(300);
      CHECK(settings.invertDir == 0, "releasing the finger toggled Reverse motor while running");
      CHECK(screen() == "home", "screen changed after release (%s)", screen().c_str());
      CHECK(motor::busy(), "motor stopped unexpectedly");
      tap(START_X, START_Y);       // the next, fresh touch must work normally
      CHECK(motor::isPaused(), "fresh tap after the abandoned touch didn't register");
  } },

  { "forced_home_while_dragging_hue", [] {
      armed();
      openSettings();
      CHECK(openRow("Accent"), "can't open accent picker");
      CHECK(screen() == "accent", "not on accent screen");
      const int h0 = settings.accentHue;
      press(120, 15);
      moveTo(150, 18, 4);
      motor::start();
      step(200);
      moveTo(220, 120, 8);
      release();
      CHECK(screen() == "home", "not home after motor start (%s)", screen().c_str());
      CHECK(settings.accentHue == h0, "unsaved accent left applied / still dragging after leaving (hue %d -> %d)", h0,
            settings.accentHue);
  } },

  { "forced_home_while_dragging_editor_dial", [] {
      armed();
      openSettings();
      CHECK(openRow("Brightness"), "no brightness row");
      int x, y;
      pt(102, 300, &x, &y);
      press(x, y);
      arcDrag(102, 300, 300, 1);     // grab the dial
      press(x, y);
      for (int i = 1; i <= 4; i++) { pt(102, 300 - i * 10, &x, &y); tx = x; ty = y; step(20); }
      motor::start();                // start switch while dragging brightness
      step(200);
      CHECK(screen() == "home", "not home (%s)", screen().c_str());
      for (int i = 5; i <= 15; i++) { pt(102, 300 - i * 10, &x, &y); tx = x; ty = y; step(20); }
      release();
      CHECK(lastBrightness == settings.brightness, "backlight left at %d%% (setting %d%%) by a drag after leaving",
            lastBrightness, settings.brightness);
  } },

  { "forced_home_from_editor", [] {
      armed();
      const int a0 = settings.autoStopS;
      tap(120, TIME_Y);                       // Manual: readout opens Auto-stop
      CHECK(screen() == "editor", "readout didn't open editor");
      press(160, 172);
      motor::start();
      step(200);
      release();
      CHECK(screen() == "home", "not home (%s)", screen().c_str());
      CHECK(settings.autoStopS == a0, "editor value committed by forced exit (%d -> %d)", a0, settings.autoStopS);
  } },

  { "direction_latched_during_run", [] {
      armed();
      tap(START_X, START_Y);
      step(1000);
      CHECK(motor::pulseUs() > 1500, "not running forward (%d us)", motor::pulseUs());
      settings.invertDir = 1;      // however it got changed, it must not flip mid-run
      step(100);
      CHECK(motor::pulseUs() > 1500, "direction flipped mid-run (%d us)", motor::pulseUs());
      tap(STOP_X, STOP_Y);
      tap(START_X, START_Y);
      step(1000);
      CHECK(motor::pulseUs() < 1500, "new run didn't use the new direction (%d us)", motor::pulseUs());
  } },

  { "editor_limits_long_press", [] {
      armed();
      tap(120, PILL_Y);                        // Manual -> Timed
      CHECK(settings.mode == MODE_TIMED, "pill didn't switch to Timed");
      tap(120, TIME_Y);
      CHECK(screen() == "editor", "no editor");
      tap(80, 172, 5000);                  // hold minus
      CHECK(has("0.5"), "min not reached / not 0.5");
      tap(160, 172, 15000);                // hold plus
      CHECK(has("60.0"), "max not reached / not 60.0");
      tap(160, 172);
      CHECK(has("60.0"), "went past max");
      tap(120, 212);
      CHECK(settings.timedDs == 600, "not saved: %d", settings.timedDs);
      CHECK(screen() == "home", "Done didn't return home");
  } },

  { "editor_arc_extremes", [] {
      armed();
      tap(120, PILL_Y);
      tap(120, TIME_Y);
      arcDrag(102, 300, DIAL0 - 10, 30);   // finish just past the start, in the gap
      CHECK(has("0.5"), "arc to start didn't give min");
      arcDrag(102, 200, DIAL100 + 10, 40);   // finish just past the end
      CHECK(has("60.0"), "arc to end didn't give max");
  } },

  { "editor_cancel_discards", [] {
      armed();
      tap(120, PILL_Y);
      tap(120, TIME_Y);
      tap(160, 172); tap(160, 172); tap(160, 172);
      drag(45, 135, 200, 135);
      CHECK(screen() == "home", "swipe didn't cancel (%s)", screen().c_str());
      CHECK(settings.timedDs == 100, "cancel saved the value (%d)", settings.timedDs);
  } },

  { "editor_sideways_dial_drag_no_cancel", [] {
      armed();
      tap(120, PILL_Y);
      tap(120, TIME_Y);
      drag(30, 80, 210, 80);
      CHECK(screen() == "editor", "dragging the dial sideways cancelled the editor");
  } },

  { "brightness_preview_restored_on_cancel", [] {
      armed();
      openSettings();
      CHECK(openRow("Brightness"), "no brightness row");
      tap(80, 172); tap(80, 172);
      CHECK(lastBrightness == 70, "no live preview (%d)", lastBrightness);
      drag(45, 135, 200, 135);
      CHECK(lastBrightness == settings.brightness, "preview %d not restored to %d", lastBrightness, settings.brightness);
  } },

  { "choice_swipe_back", [] {
      armed();
      openSettings();
      CHECK(openRow("Mode"), "no Mode row");
      CHECK(screen() == "choice", "no choice screen");
      drag(40, 120, 200, 120);
      CHECK(screen() == "page", "swipe right on choice screen didn't go back (%s)", screen().c_str());
  } },

  { "choice_gap_taps_do_nothing", [] {
      armed();
      openSettings();
      openRow("Mode");
      const int m0 = settings.mode;
      tap(120, 138); tap(120, 80); tap(120, 196); tap(30, 120); tap(210, 120);   // Manual/Timed sit at 114 and 162
      CHECK(screen() == "choice", "gap tap left the choice screen (%s)", screen().c_str());
      CHECK(settings.mode == m0, "gap tap changed mode");
      tapText("Timed");
      CHECK(settings.mode == MODE_TIMED && screen() == "page", "choosing Timed failed");
  } },

  { "confirm_swipe_back", [] {
      armed();
      openSettings();
      CHECK(openRow("Reset settings"), "no reset row");
      CHECK(screen() == "confirm", "no confirm screen");
      drag(40, 120, 200, 120);
      CHECK(screen() == "page", "swipe right on confirm didn't go back (%s)", screen().c_str());
  } },

  { "confirm_cancel_and_reset", [] {
      armed();
      openSettings();
      openRow("Reverse motor");
      CHECK(settings.invertDir == 1, "toggle failed");
      openRow("Reset settings");
      tapText("Cancel");
      CHECK(settings.invertDir == 1 && screen() == "page", "cancel changed settings or screen");
      openRow("Reset settings");
      tapText("Reset");
      CHECK(settings.invertDir == 0, "reset didn't reset");
      CHECK(screen() == "page", "not back in settings");
  } },

  { "accent_blank_taps_do_nothing", [] {
      armed();
      openSettings();
      openRow("Accent");
      const int h0 = settings.accentHue, s0 = settings.accentSat;
      tap(120, PILL_Y); tap(120, 156); tap(60, 120); tap(180, 120); tap(120, 172);
      CHECK(screen() == "accent", "left accent screen (%s)", screen().c_str());
      CHECK(settings.accentHue == h0 && settings.accentSat == s0, "blank tap changed colour (%d,%d)",
            settings.accentHue, settings.accentSat);
  } },

  { "accent_hue_wraps_smoothly_through_red", [] {
      armed();
      openSettings();
      openRow("Accent");
      int last = -1, worst = 0;
      arcDrag(105, 240, 300, 30, [&] {
        int h = settings.accentHue;
        if (last >= 0) { int d = abs(h - last); d = std::min(d, 360 - d); worst = std::max(worst, d); }
        last = h;
      });
      CHECK(worst <= 10, "hue jumped by %d degrees in one step", worst);
      CHECK(settings.accentHue >= 25 && settings.accentHue <= 35, "ended at hue %d, expected ~30", settings.accentHue);
  } },

  { "accent_sat_overdrag_clamps", [] {
      armed();
      openSettings();
      openRow("Accent");
      int x, y;
      pt(78, 38, &x, &y);
      press(x, y);
      moveTo(200, 60, 10);   // up and over the top right
      release();
      CHECK(settings.accentSat == 100, "over-dragging right end gave sat %d", settings.accentSat);
      pt(78, 142, &x, &y);
      press(x, y);
      moveTo(40, 60, 10);    // up and over the top left
      release();
      CHECK(settings.accentSat == 0, "over-dragging left end gave sat %d", settings.accentSat);
  } },

  { "accent_drag_from_centre_does_nothing", [] {
      armed();
      openSettings();
      openRow("Accent");
      const int h0 = settings.accentHue;
      drag(152, 150, 225, 140);
      CHECK(settings.accentHue == h0, "drag starting in the centre changed hue");
  } },

  { "accent_done_and_cancel", [] {
      armed();
      openSettings();
      openRow("Accent");
      arcDrag(105, 280, 330, 10);
      const int h1 = settings.accentHue;
      tap(120, 114);
      CHECK(screen() == "page" && settings.accentHue == h1, "Done didn't keep colour");
      openRow("Accent");
      arcDrag(105, 100, 160, 10);
      drag(45, 120, 200, 120);
      CHECK(screen() == "page", "cancel swipe failed (%s)", screen().c_str());
      CHECK(settings.accentHue == h1, "cancel didn't restore hue (%d vs %d)", settings.accentHue, h1);
  } },

  { "transition_race_taps", [] {
      armed();
      // tap gear, then tap again mid-transition, several patterns
      for (int delay = 0; delay <= 160; delay += 40) {
        tx = GEAR_X; ty = GEAR_Y; tdown = true; step(60); tdown = false; step(delay);
        tap(120, 120);
        step(400);
        // whatever happened, we must be able to get home and back
        for (int i = 0; i < 4 && screen() != "home"; i++) {
          if (screen() == "choice") tapText("Manual");
          else if (screen() == "confirm") tapText("Cancel");
          else drag(45, 135, 200, 135);
        }
        CHECK(screen() == "home", "stuck on %s after race (delay %d)", screen().c_str(), delay);
        CHECK(openSettings(), "gear stopped working after race (delay %d)", delay);
        drag(45, 135, 200, 135);
      }
  } },

  { "jam_clear_while_arming_is_ignored", [] {
      step(300);
      CHECK(showRow(LV_SYMBOL_REFRESH "  Clear jam now"), "no jam row");
      motor::begin();              // scrolling took a while: put the ESC back into arming
      CHECK(tapText(LV_SYMBOL_REFRESH "  Clear jam now"), "couldn't tap jam row");
      CHECK(screen() == "home", "jam row didn't return home");
      CHECK(!motor::busy(), "jam clear started while arming");
      armed();
      CHECK(!motor::busy(), "jam clear started later by itself");
  } },

  { "external_start_while_in_choice_or_confirm", [] {
      armed();
      openSettings();
      openRow("Mode");
      motor::start();
      step(200);
      CHECK(screen() == "home", "choice screen not left on motor start");
      motor::stop();
      step(200);
      openSettings();
      openRow("Reset settings");
      motor::start();
      step(200);
      CHECK(screen() == "home", "confirm screen not left on motor start");
      const int inv = settings.invertDir;
      tap(120, 162);   // where Reset was
      CHECK(settings.invertDir == inv && motor::busy(), "stale tap reset settings or stopped motor");
  } },

  { "lvgl_memory_headroom", [] {
      armed();
      settings.experimental = 1;               // every row showing
      const char* rows[] = { "Mode", "Reverse motor", "Min power", LV_SYMBOL_REFRESH "  Clear jam now", "Accent",
                             "Brightness", "Neutral", "Step 5", "Reset settings", "Start switch" };
      for (const char* r : rows) {
        if (motor::busy()) { motor::stop(); step(300); }
        openRow(r);
        if (screen() == "accent") arcDrag(105, 200, 330, 20);   // exercise the colour wheel drawing
        step(500);
        gotoGroupList();
      }
#if LV_USE_STDLIB_MALLOC == LV_STDLIB_BUILTIN
      lv_mem_monitor_t m;
      lv_mem_monitor(&m);
      printf("    LVGL memory: peak %u of %u bytes (%u%%)\n", (unsigned)m.max_used, (unsigned)m.total_size,
             (unsigned)(m.max_used * 100 / m.total_size));
      CHECK(m.max_used < m.total_size * 3 / 4, "LVGL memory peak %u is over 75%% of the %u byte pool",
            (unsigned)m.max_used, (unsigned)m.total_size);
#else
      printf("    (this board's LVGL uses PSRAM through malloc: no fixed pool to check)\n");
#endif
  } },

  { "slide_off_and_back_on_stays_cancelled", [] {   // deliberate: a cancelled start needs a fresh tap
      armed();
      press(START_X, START_Y);
      moveTo(40, 150, 8);
      moveTo(START_X, START_Y, 8);
      release();
      CHECK(!motor::busy(), "a start cancelled by sliding off re-armed when sliding back");
  } },

  { "editor_repeat_stops_when_sliding_off", [] {
      armed();
      tap(120, TIME_Y);                       // Auto-stop editor (step 5 s)
      press(160, 172);
      step(1500);                          // long press repeat running
      moveTo(150, 120, 6);                 // slide off onto the value text
      Lbl l; findText(LV_SYMBOL_MINUS, &l);
      std::string v0;
      for (auto& x : labels()) if (x.cy > 90 && x.cy < 110) v0 = x.text;
      step(1500);
      std::string v1;
      for (auto& x : labels()) if (x.cy > 90 && x.cy < 110) v1 = x.text;
      release();
      CHECK(v0 == v1, "value kept changing after sliding off + (%s -> %s)", v0.c_str(), v1.c_str());
      CHECK(screen() == "editor", "left the editor");
  } },

  { "swipe_from_choice_button_doesnt_select", [] {
      armed();
      openSettings();
      openRow("Mode");
      drag(60, 162, 220, 162);             // starts on the "Timed" button
      CHECK(screen() == "page", "swipe didn't go back (%s)", screen().c_str());
      CHECK(settings.mode == MODE_MANUAL, "swipe selected an option (mode %d)", settings.mode);
  } },

  { "mode_pill_cycles", [] {
      armed();
      tap(120, PILL_Y); CHECK(settings.mode == MODE_TIMED, "1st tap");
      tap(120, PILL_Y); CHECK(settings.mode == MODE_MANUAL, "2nd tap: Profile offered with experimental off");
      CHECK(has("MANUAL"), "pill text not updated");
      settings.experimental = 1;
      tap(120, PILL_Y); tap(120, PILL_Y); CHECK(settings.mode == MODE_PROFILE && has("PROFILE"), "experimental on: no Profile");
      tap(120, PILL_Y); CHECK(settings.mode == MODE_MANUAL, "Profile didn't cycle back to Manual");
  } },

  { "readout_opens_right_editor_per_mode", [] {
      armed();
      tap(120, TIME_Y); CHECK(has("AUTO-STOP"), "Manual readout should edit Auto-stop"); drag(45, 135, 200, 135);
      tap(120, PILL_Y);
      tap(120, TIME_Y); CHECK(has("RUN TIME"), "Timed readout should edit Run time"); drag(45, 135, 200, 135);
      settings.experimental = 1;
      tap(120, PILL_Y);
      tap(120, TIME_Y); CHECK(screen() == "page" && has("Step 1"), "Profile readout should open the profile steps");
      drag(40, 120, 200, 120);
      CHECK(screen() == "home", "back from the steps opened from home should go home (%s)", screen().c_str());
  } },

  { "double_tap_clear_jam_keeps_running", [] {
      armed();
      showRow(LV_SYMBOL_REFRESH "  Clear jam now");
      Lbl l; findText(LV_SYMBOL_REFRESH "  Clear jam now", &l);
      for (int i = 0; i < 2; i++) { tx = l.cx; ty = l.cy; tdown = true; step(60); tdown = false; step(120); }
      step(200);
      CHECK(motor::busy() && motor::isJamClear(), "second tap of a double-tap cancelled the jam clear");
  } },

  { "double_tap_back_stays_home", [] {
      armed();
      openSettings();
      const int m0 = settings.mode;
      Lbl l; findText(LV_SYMBOL_LEFT "  Back", &l);
      for (int i = 0; i < 2; i++) { tx = l.cx; ty = l.cy; tdown = true; step(60); tdown = false; step(120); }
      step(300);
      CHECK(screen() == "home", "double-tapping Back ended on %s", screen().c_str());
      CHECK(settings.mode == m0, "second tap of the double-tap changed the mode");
  } },

  { "double_tap_gear_stays_in_settings_top", [] {
      armed();
      for (int i = 0; i < 2; i++) { tx = GEAR_X; ty = GEAR_Y; tdown = true; step(60); tdown = false; step(120); }
      step(300);
      CHECK(screen() == "settings", "double-tapping the gear ended on %s", screen().c_str());
  } },

  { "double_tap_start_pause_still_works", [] {   // same screen: both taps must count
      armed();
      for (int i = 0; i < 2; i++) { tx = START_X; ty = START_Y; tdown = true; step(60); tdown = false; step(120); }
      step(300);
      CHECK(motor::isPaused(), "start+pause double tap didn't leave it paused");
  } },

  { "tap_to_stop_fling_doesnt_open_row", [] {
      armed();
      openSettings();
      press(200, 210);
      moveTo(200, 40, 4, 10);      // fast flick
      tdown = false; step(30);     // lift; list keeps gliding
      tap(120, 120);               // tap to stop it
      step(300);
      CHECK(screen() == "settings", "tap to stop a fling opened %s", screen().c_str());
  } },

  // ---- screen saving (AMOLED burn-in) -------------------------------------------
  { "screen_dims_then_switches_off", [] {
      armed();
      tap(60, 150);                            // blank area: counts as activity
      step(DIM_AFTER_MS - 2000);
      CHECK(lastBrightness == settings.brightness && !screenAsleep, "dimmed too early (brightness %d)", lastBrightness);
      step(3000);
      CHECK(lastBrightness == DIM_BRIGHTNESS && !screenAsleep, "didn't dim after %d s untouched (brightness %d)",
            DIM_AFTER_MS / 1000, lastBrightness);
      step(SCREEN_OFF_AFTER_MS - DIM_AFTER_MS);
      CHECK(screenAsleep, "screen didn't switch off after %d minutes", SCREEN_OFF_AFTER_MS / 60000);
  } },

  { "waking_touch_doesnt_press_anything", [] {
      armed();
      step(SCREEN_OFF_AFTER_MS + 1000);
      CHECK(screenAsleep, "screen not off");
      tap(START_X, START_Y);
      CHECK(!screenAsleep && lastBrightness == settings.brightness, "touch didn't wake the screen fully");
      CHECK(!motor::busy(), "the touch that woke the screen also started the motor");
      tap(START_X, START_Y);
      CHECK(motor::busy(), "the next tap after waking didn't work");
  } },

  { "dimmed_screen_still_works", [] {
      armed();
      step(DIM_AFTER_MS + 1000);
      CHECK(lastBrightness == DIM_BRIGHTNESS, "not dimmed");
      tap(START_X, START_Y);
      CHECK(motor::busy(), "a tap on the dimmed (but visible) screen should work");
      CHECK(lastBrightness == settings.brightness, "brightness not restored by the tap");
  } },

  { "never_dims_while_running_or_paused", [] {
      armed();
      settings.autoStopS = 600;
      tap(START_X, START_Y);
      step(DIM_AFTER_MS * 3);
      CHECK(motor::busy() && lastBrightness == settings.brightness && !screenAsleep, "dimmed while grinding");
      tap(START_X, START_Y);                   // pause
      step(SCREEN_OFF_AFTER_MS + 1000);
      CHECK(motor::isPaused() && lastBrightness == settings.brightness && !screenAsleep, "dimmed or off while paused");
  } },

  { "start_switch_or_button_wakes_screen", [] {
      armed();
      step(SCREEN_OFF_AFTER_MS + 1000);
      CHECK(screenAsleep, "screen not off");
      lv_display_trigger_activity(nullptr);    // what the sketch does on a switch or button change
      step(100);
      CHECK(!screenAsleep && lastBrightness == settings.brightness, "external activity didn't wake the screen");
  } },

  // ---- jam clear defaults ------------------------------------------------------
  { "jam_defaults", [] {
      CHECK(settings.jamPowerPct == 100 && settings.jamRevDs == 2 && settings.jamFwdDs == 2 && settings.jamCycles == 5,
            "fresh defaults %d%% %d %d x%d", settings.jamPowerPct, settings.jamRevDs, settings.jamFwdDs, settings.jamCycles);
  } },

  { "saved_v3_settings_get_new_jam_defaults", [] {
      auto saveV3 = [](const OldSettings& s) { saveOld(3, s); };
      OldSettings old = oldDefaults();          // a board saved by v1.2.1: old jam defaults, some custom values
      old.jamPowerPct = 40; old.jamRevDs = 5; old.jamFwdDs = 5; old.jamCycles = 3;
      old.accentHue = 30; old.minPowerPct = 22; old.invertDir = 1;
      saveV3(old);
      settingsLoad();
      CHECK(settings.jamPowerPct == 100 && settings.jamRevDs == 2 && settings.jamFwdDs == 2 && settings.jamCycles == 5,
            "old jam defaults not updated: %d%% %d %d x%d", settings.jamPowerPct, settings.jamRevDs, settings.jamFwdDs, settings.jamCycles);
      CHECK(settings.accentHue == 30 && settings.minPowerPct == 22 && settings.invertDir == 1, "other saved settings were lost");
      Preferences p;
      p.begin("grinder", true);
      CHECK(p.getUShort("ver", 0) == 5, "migrated settings weren't saved as v5");
      p.end();

      old.jamPowerPct = 70; old.jamCycles = 4;  // hand-tuned values must survive
      saveV3(old);
      settingsLoad();
      CHECK(settings.jamPowerPct == 70 && settings.jamCycles == 4 && settings.jamRevDs == 2, "custom jam values overwritten: %d%% x%d",
            settings.jamPowerPct, settings.jamCycles);
  } },

  // ---- swipe up for settings --------------------------------------------------
  { "swipe_up_opens_settings", [] {
      armed();
      drag(60, 165, 60, 75);                   // blank area
      CHECK(screen() == "settings", "swipe up from a blank area ended on %s", screen().c_str());
      drag(40, 120, 200, 120);                 // back home
      const int m0 = settings.mode;
      drag(START_X, START_Y - 10, START_X, START_Y - 110);   // starting on the start button
      CHECK(screen() == "settings" && !motor::busy(), "swipe up from start: screen %s, busy %d", screen().c_str(), motor::busy());
      drag(40, 120, 200, 120);
      drag(120, PILL_Y + 4, 120, PILL_Y - 60 < 5 ? 5 : PILL_Y - 50);   // from the mode pill
      CHECK(settings.mode == m0, "swipe up from the pill also changed the mode");
  } },

  { "swipe_up_ignored_while_running", [] {
      armed();
      tap(START_X, START_Y);
      drag(60, 165, 60, 75);
      CHECK(screen() == "home" && motor::busy() && !motor::isPaused(), "swipe up while grinding: screen %s", screen().c_str());
      tap(START_X, START_Y);                   // paused
      drag(60, 165, 60, 75);
      CHECK(screen() == "home" && motor::isPaused(), "swipe up while paused: screen %s", screen().c_str());
  } },

  { "dragging_ring_upwards_doesnt_open_settings", [] {
      armed();
      const int s0 = settings.speedPct;
      arcDrag(102, 215, 265, 20);              // left side of the ring, finger moving up
      CHECK(screen() == "home", "dragging the ring upwards opened %s", screen().c_str());
      CHECK(settings.speedPct > s0 - 40 && settings.speedPct != s0, "ring drag didn't change speed (%d -> %d)", s0, settings.speedPct);
  } },

  // ---- pause / resume ----------------------------------------------------
  { "pause_freezes_timed_countdown", [] {
      armed();
      tap(120, PILL_Y);                        // Timed, 10 s
      tap(START_X, START_Y);
      step(3000);
      tap(START_X, START_Y);                   // pause
      const uint32_t r1 = motor::remainingMs();
      step(5000);
      CHECK(motor::isPaused() && motor::remainingMs() == r1, "countdown moved while paused (%u -> %u)", r1, motor::remainingMs());
      tap(START_X, START_Y);                   // resume
      step(2000);
      CHECK(abs((int)motor::remainingMs() - (int)(r1 - 2000)) < 400, "countdown after resume %u, expected ~%u", motor::remainingMs(), r1 - 2000);
      step(r1 - 2000 + 600);
      CHECK(!motor::busy() && has("DONE"), "timed run didn't finish after its 10 s of running time");
  } },

  { "paused_time_doesnt_count_towards_auto_stop", [] {
      armed();
      settings.autoStopS = 10;
      tap(START_X, START_Y);
      step(6000);
      tap(START_X, START_Y);                   // pause
      step(20000);
      CHECK(motor::isPaused(), "auto-stop fired while paused");
      tap(START_X, START_Y);
      step(2500);
      CHECK(motor::busy() && !motor::isPaused(), "stopped before 10 s of running time");
      step(2500);
      CHECK(!motor::busy() && has("AUTO-STOP"), "auto-stop didn't fire after 10 s of running time");
  } },

  { "resume_ramps_up_from_min_power", [] {
      armed();
      settings.rampDs = 30;
      tap(START_X, START_Y);
      step(4000);
      const int full = motor::outputPct();
      tap(START_X, START_Y);
      CHECK(motor::outputPct() == 0, "pause didn't drop to neutral");
      tap(START_X, START_Y);
      step(20);
      CHECK(motor::outputPct() >= settings.minPowerPct && motor::outputPct() < full, "resume jumped to %d%% (full %d%%)", motor::outputPct(), full);
  } },

  // ---- jam button ------------------------------------------------------------
  { "jam_tap_runs_sequence", [] {
      armed();
      int lo = 0, hi = 0;
      tap(JAM_X, JAM_Y);
      CHECK(motor::isJamClear() && has("JAM CLEAR"), "tap didn't start jam clearing");
      for (int i = 0; i < 1200 && motor::busy(); i++) { step(5); lo = std::min(lo, motor::outputPct()); hi = std::max(hi, motor::outputPct()); }
      step(200);                               // let the screen refresh
      CHECK(!motor::busy() && has("DONE"), "jam sequence didn't finish");
      CHECK(lo < 0 && hi > 0, "expected reverse and forward bursts (lo %d hi %d)", lo, hi);
  } },

  { "jam_tap_again_cancels", [] {
      armed();
      tap(JAM_X, JAM_Y);
      step(600);
      tap(JAM_X, JAM_Y);
      CHECK(!motor::busy() && motor::outputPct() == 0, "second tap didn't cancel jam clearing");
  } },

  { "jam_hold_runs_until_released", [] {
      armed();
      press(JAM_X, JAM_Y);
      step(6000);
      CHECK(motor::isJamHold() && motor::steps() == 0 && motor::step() >= 3, "hold isn't cycling (step %d)", motor::step());
      tdown = false;
      step(40);
      CHECK(!motor::busy() && motor::outputPct() == 0, "letting go didn't stop jam clearing");
      step(300);
  } },

  { "jam_hold_slide_off_stops", [] {
      armed();
      press(JAM_X, JAM_Y);
      step(1500);
      CHECK(motor::isJamHold(), "hold didn't start");
      moveTo(JAM_X + 60, JAM_Y - 60, 6);
      CHECK(!motor::busy(), "sliding off the held jam button didn't stop it");
      release();
  } },

  { "jam_hold_safety_cap", [] {
      armed();
      press(JAM_X, JAM_Y);
      step(31000);
      CHECK(!motor::busy() && has("AUTO-STOP"), "held jam clearing wasn't capped at 30 s");
      release();
      CHECK(!motor::busy(), "release after the cap restarted something");
  } },

  { "jam_during_grind_pauses_then_returns", [] {
      armed();
      tap(START_X, START_Y);
      step(2000);
      tx = JAM_X; ty = JAM_Y; tdown = true; step(80); tdown = false;
      for (int i = 0; i < 20 && !motor::isJamClear(); i++) step(5);   // jam starts when the finger lifts
      int peak = 0;
      for (int i = 0; i < 80; i++) { step(5); peak = std::max(peak, abs(motor::outputPct())); }   // first 400 ms of it
      CHECK(motor::isJamClear(), "jam didn't start during the grind");
      CHECK(peak == 0, "no neutral lead-in before reversing (output reached %d%%)", peak);
      const uint32_t el = motor::elapsedMs();
      for (int i = 0; i < 2000 && motor::isJamClear(); i++) step(5);
      CHECK(motor::isPaused() && has("PAUSED"), "grind didn't come back paused after jam clearing");
      CHECK(motor::elapsedMs() == el, "grind timer moved during jam clearing (%u -> %u)", el, motor::elapsedMs());
      tap(START_X, START_Y);
      CHECK(motor::busy() && !motor::isPaused() && !motor::isJamClear(), "couldn't resume the grind");
  } },

  { "stop_during_jam_from_grind_stops_everything", [] {
      armed();
      tap(START_X, START_Y);
      step(1000);
      tap(JAM_X, JAM_Y);
      step(800);
      tap(STOP_X, STOP_Y);
      CHECK(!motor::busy() && motor::outputPct() == 0, "stop during jam didn't stop everything");
  } },

  { "middle_button_disabled_during_jam", [] {
      armed();
      tap(JAM_X, JAM_Y);
      step(200);
      tap(START_X, START_Y);
      CHECK(motor::isJamClear() && !motor::isPaused(), "middle button acted during jam clearing");
      for (int i = 0; i < 2000 && motor::busy(); i++) step(5);
      CHECK(!motor::busy(), "a grind started after jam clearing");
  } },

  // ---- settings and mode pill -----------------------------------------------
  { "grind_page_shows_only_mode_settings", [] {
      armed();
      CHECK(openGroup("Grind"), "can't open Grind");
      CHECK(!has("Run time"), "Manual: Run time showing");
      openRow("Mode"); tapText("Timed");
      CHECK(screen() == "page" && has("Run time"), "Timed: expected Run time");
      openRow("Mode"); tapText("Manual");
      CHECK(screen() == "page" && !has("Run time"), "Manual again: Run time still showing");
  } },

  { "mode_pill_easy_to_hit", [] {
      armed();
      tap(120, PILL_Y - 20);                   // above the pill
      CHECK(settings.mode == MODE_TIMED, "tap just above the pill missed");
      tap(66, PILL_Y);                          // left of the pill
      CHECK(settings.mode == MODE_MANUAL, "tap just left of the pill missed");
      tap(120, PILL_Y + 8);
      CHECK(settings.mode == MODE_TIMED, "tap on the pill's lower edge missed");
      CHECK(screen() == "home", "a pill tap opened the editor");
  } },

  // ---- experimental: grind profiles ---------------------------------------------
  { "pulse_mode_is_gone", [] {
      armed();
      for (int i = 0; i < 4; i++) { tap(120, PILL_Y); CHECK(!has("PULSE") && !has("PROFILE"), "pill offered a third mode"); }
      openSettings();
      openRow("Mode");
      CHECK(has("Manual") && has("Timed") && !has("Pulse") && !has("Profile"), "mode list should be Manual and Timed only");
  } },

  { "experimental_off_hides_profile_steps", [] {
      armed();
      CHECK(settings.experimental == 0, "experimental should default to off");
      CHECK(openGroup("Experimental"), "no Experimental page");
      CHECK(has("Experimental") && has("Off"), "no Experimental checkbox showing Off");
      CHECK(!has("Step 1") && !has("Step 5"), "profile steps showing with experimental off");
  } },

  { "experimental_on_shows_steps_and_profile_mode", [] {
      armed();
      CHECK(openRow("Experimental") && settings.experimental == 1, "tapping Experimental didn't switch it on");
      CHECK(screen() == "page" && has("On"), "toggle should stay on the page and read On");
      CHECK(scrollTo("Step 1") && has("30% 10.0 s"), "Step 1 should read 30%% 10.0 s");
      CHECK(scrollTo("Step 5") && has("100% 3.0 s"), "Step 5 should read 100%% 3.0 s");
      CHECK(openRow("Mode") && has("Manual") && has("Timed") && has("Profile"), "Profile not in the mode list");
      tapText("Profile");
      CHECK(settings.mode == MODE_PROFILE && screen() == "page", "choosing Profile failed");
      goHomeOrFail("after picking Profile");
      CHECK(has("PROFILE") && has("48.0") && has("5 STEPS"), "home should show PROFILE, 48.0 and 5 STEPS");
  } },

  { "experimental_off_falls_back_to_manual", [] {
      armed();
      CHECK(enableProfile(), "couldn't pick Profile");
      CHECK(openRow("Experimental") && settings.experimental == 0, "didn't switch off");
      CHECK(settings.mode == MODE_MANUAL, "mode stayed Profile with experimental off (%d)", settings.mode);
      CHECK(!has("Step 1"), "steps still showing after switching off");
      goHomeOrFail("after switching off");
      CHECK(has("MANUAL"), "home pill not back to MANUAL");
  } },

  { "profile_runs_each_step_in_turn", [] {
      armed();
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      tap(START_X, START_Y);
      CHECK(motor::phase() == PH_PROFILE, "start didn't run the profile");
      // Default profile: 30% 10 s, 50% 5 s, 70% 10 s, 40% 20 s, 100% 3 s. Check the middle of each step.
      const int pct[] = { 30, 50, 70, 40, 100 };
      const int mid[] = { 5000, 12500, 20000, 35000, 46500 };
      const uint32_t t0 = fakeMs - motor::elapsedMs();   // when the run started
      for (int i = 0; i < 5; i++) {
        step(t0 + mid[i] - fakeMs);
        char want[16]; snprintf(want, sizeof want, "STEP %d/5", i + 1);
        char spd[8];   snprintf(spd, sizeof spd, "%d%%", pct[i]);
        CHECK(motor::step() == i + 1 && has(want), "t=%d: expected %s (step %d)", mid[i], want, motor::step());
        CHECK(abs(motor::outputPct() - dialOut(pct[i])) <= 1, "step %d output %d%%, expected %d%%", i + 1, motor::outputPct(), dialOut(pct[i]));
        CHECK(has(spd), "ring label should show %s", spd);
      }
      step(t0 + 48600 - fakeMs);
      CHECK(!motor::busy() && has("DONE"), "profile didn't finish after 48 s");
  } },

  { "profile_countdown_shows_remaining_time", [] {
      armed();
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      tap(START_X, START_Y);
      step(10000 - motor::elapsedMs());         // 10 s in: 38 s to go
      const int rem = (int)motor::remainingMs();
      CHECK(abs(rem - 38000) < 200, "remaining %d ms, expected ~38000", rem);
      CHECK(has("38.0") || has("38.1"), "readout doesn't show ~38 s remaining");
  } },

  { "profile_skips_steps_with_no_time", [] {
      armed();
      settings.step2Ds = 0; settings.step4Ds = 0;   // 30% 10 s, 70% 10 s, 100% 3 s
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      CHECK(has("23.0") && has("3 STEPS"), "idle readout should be 23.0 and 3 STEPS");
      tap(START_X, START_Y);
      step(12000);
      CHECK(motor::step() == 2 && motor::steps() == 3 && has("STEP 2/3"), "second used step should read 2/3");
      CHECK(abs(motor::outputPct() - dialOut(70)) <= 1, "skipped step's speed used (%d%%)", motor::outputPct());
      step(12000);
      CHECK(!motor::busy(), "profile ran past its 23 s");
  } },

  { "profile_zero_speed_step_rests_the_motor", [] {
      armed();
      settings.step2Pct = 0;                    // 50% -> 0% for 5 s
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      tap(START_X, START_Y);
      step(12000);
      CHECK(motor::busy() && motor::step() == 2 && motor::outputPct() == 0, "0%% step should rest the motor (%d%%)", motor::outputPct());
      step(5000);
      CHECK(motor::step() == 3 && motor::outputPct() > 0, "motor didn't start again after the rest");
  } },

  { "profile_pause_keeps_step_and_time", [] {
      armed();
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      tap(START_X, START_Y);
      step(12000);                              // in step 2
      tap(START_X, START_Y);                    // pause
      const uint32_t r1 = motor::remainingMs();
      step(30000);
      CHECK(motor::isPaused() && motor::remainingMs() == r1 && motor::step() == 2, "pause didn't hold step 2 and the time");
      CHECK(has("PAUSED") && has("STEP 2/5"), "paused readout wrong");
      tap(START_X, START_Y);                    // resume
      step(2000);
      CHECK(motor::step() == 2 && motor::outputPct() > 0, "resume didn't carry on with step 2");
      step(r1 - 2000 + 600);
      CHECK(!motor::busy() && has("DONE"), "profile didn't finish after resume");
  } },

  { "jam_mid_profile_returns_to_the_paused_step", [] {
      armed();
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      tap(START_X, START_Y);
      step(21000);                              // step 3
      tap(JAM_X, JAM_Y);
      CHECK(motor::isJamClear() && has("CYCLE"), "jam didn't start mid-profile");
      for (int i = 0; i < 2000 && motor::isJamClear(); i++) step(5);
      step(200);
      CHECK(motor::isPaused() && motor::step() == 3 && motor::steps() == 5, "after the jam: paused %d step %d/%d",
            motor::isPaused(), motor::step(), motor::steps());
      CHECK(has("STEP 3/5"), "readout after the jam should be STEP 3/5");
      tap(START_X, START_Y);
      step(1000);
      CHECK(motor::phase() == PH_PROFILE && abs(motor::outputPct() - dialOut(70)) <= 1, "didn't resume step 3 at 70%%");
  } },

  { "profile_ring_follows_steps_and_cant_be_dragged", [] {
      armed();
      settings.speedPct = 60;
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      CHECK(has("30%"), "idle ring should show step 1's 30%%");
      arcDrag(102, 200, 330, 20);
      CHECK(settings.speedPct == 60 && has("30%"), "ring drag changed the speed in Profile mode (%d, %s)", settings.speedPct, screen().c_str());
      tap(START_X, START_Y);
      step(21000);
      CHECK(has("70%"), "ring label should follow step 3 (70%%)");
      motor::stop();
      step(300);
      tap(120, PILL_Y);                         // Profile -> Manual
      CHECK(settings.mode == MODE_MANUAL && has("60%"), "back in Manual the ring should show the dial's 60%%");
      arcDrag(102, 300, 330, 10);
      CHECK(settings.speedPct != 60, "ring stopped working in Manual");
  } },

  { "profile_step_editor_goes_speed_then_time", [] {
      armed();
      CHECK(openRow("Experimental"), "no Experimental row");
      CHECK(openRow("Step 2"), "no Step 2 row");
      CHECK(screen() == "editor" && has("STEP 2 SPEED") && has(LV_SYMBOL_RIGHT), "speed editor with a next button expected");
      tap(160, 172); tap(160, 172);            // 50 -> 52
      tap(120, 212);                            // next
      CHECK(screen() == "editor" && has("STEP 2 TIME") && has(LV_SYMBOL_OK), "time editor expected after next");
      CHECK(settings.step2Pct == 52, "speed not saved on next (%d)", settings.step2Pct);
      tap(80, 172);                             // 5.0 -> 4.9
      tap(120, 212);
      CHECK(screen() == "page" && settings.step2Ds == 49, "time not saved / not back on the page (%d)", settings.step2Ds);
      CHECK(has("52% 4.9 s"), "row value not updated");
  } },

  { "profile_step_double_tap_next_doesnt_skip_time", [] {
      armed();
      openRow("Experimental");
      openRow("Step 3");
      for (int i = 0; i < 2; i++) { tx = 120; ty = 212; tdown = true; step(50); tdown = false; step(90); }
      step(400);
      CHECK(screen() == "editor" && has("STEP 3 TIME"), "double tap on next skipped past the time editor");
  } },

  { "profile_step_time_can_be_switched_off", [] {
      armed();
      openRow("Experimental");
      openRow("Step 4");
      tap(120, 212);                            // keep the speed
      tap(80, 172, 9000);                       // hold minus down to 0
      CHECK(has("0.0") && has("STEP OFF"), "time 0 should read STEP OFF");
      tap(120, 212);
      CHECK(settings.step4Ds == 0 && has("Off"), "step 4 not switched off");
      openRow("Step 1");
      tap(120, 212);
      tap(80, 172, 9000);
      CHECK(has("0.1") && !has("STEP OFF"), "step 1 must keep a time, so a profile is never empty");
  } },

  { "saved_v4_settings_keep_values_and_drop_pulse", [] {
      OldSettings old = oldDefaults();          // a board on v1.3.0 left in Pulse mode
      old.mode = 2; old.speedPct = 44; old.timedDs = 250; old.accentHue = 300; old.jamCycles = 7; old.escMidUs = 1510;
      saveOld(4, old);
      settingsLoad();
      CHECK(settings.mode == MODE_MANUAL, "Pulse should come back as Manual (%d)", settings.mode);
      CHECK(settings.speedPct == 44 && settings.timedDs == 250 && settings.accentHue == 300 && settings.jamCycles == 7 &&
            settings.escMidUs == 1510, "saved values lost in the v4 -> v5 move");
      CHECK(settings.experimental == 0 && settings.step1Pct == 30 && settings.step5Ds == 30, "new settings not on their defaults");
      old.mode = MODE_TIMED;
      saveOld(4, old);
      settingsLoad();
      CHECK(settings.mode == MODE_TIMED, "Timed mode not kept");
  } },

  // ---- soft stop ----------------------------------------------------------------
  { "soft_stop_on_stop_button", [] {
      armed();
      tap(START_X, START_Y);
      step(3000);
      const int full = motor::outputPct();
      tx = STOP_X; ty = STOP_Y; tdown = true; step(80); tdown = false;
      while (motor::busy() && fakeMs < 60000) step(5);
      CHECK(!motor::busy(), "stop button didn't stop");
      const uint32_t ts = fakeMs;
      CHECK(motor::outputPct() > full / 2, "output cut at stop (%d%% from %d%%)", motor::outputPct(), full);
      int prev = motor::outputPct(), at125 = -1;
      while (fakeMs - ts < 300) {
        step(5);
        CHECK(motor::outputPct() <= prev, "output rose during the ramp-out (%d -> %d)", prev, motor::outputPct());
        prev = motor::outputPct();
        if (at125 < 0 && fakeMs - ts >= 125) at125 = prev;
      }
      CHECK(at125 > full / 4 && at125 < full * 3 / 4, "half way through the 0.25 s ramp-out the output was %d%% of %d%%", at125, full);
      CHECK(motor::outputPct() == 0 && motor::pulseUs() == settings.escMidUs, "not at neutral after the ramp-out");
  } },

  { "soft_stop_on_pause", [] {
      armed();
      tap(START_X, START_Y);
      step(3000);
      const int full = motor::outputPct();
      motor::pause();
      CHECK(motor::isPaused() && motor::outputPct() == full, "pause cut the output straight away (%d%%)", motor::outputPct());
      step(120);
      CHECK(motor::outputPct() > 0 && motor::outputPct() < full, "pause should be ramping out (%d%%)", motor::outputPct());
      step(150);
      CHECK(motor::outputPct() == 0, "pause didn't reach neutral in 0.25 s (%d%%)", motor::outputPct());
  } },

  { "soft_stop_at_end_of_timed_run", [] {
      armed();
      tap(120, PILL_Y);                        // Timed, 10 s
      tap(START_X, START_Y);
      while (motor::busy() && fakeMs < 60000) step(5);
      CHECK(motor::outputPct() > 0, "timed run cut straight to neutral at the end");
      step(SOFT_STOP_MS + 10);
      CHECK(motor::outputPct() == 0 && has("DONE"), "timed run didn't ramp out to neutral and show DONE");
  } },

  { "soft_stop_at_end_of_profile", [] {
      armed();
      CHECK(enableProfile(), "couldn't pick Profile");
      goHomeOrFail("before start");
      tap(START_X, START_Y);
      while (motor::busy() && fakeMs < 200000) step(5);
      CHECK(motor::outputPct() > 50, "profile's 100%% last step cut straight to neutral (%d%%)", motor::outputPct());
      step(SOFT_STOP_MS + 10);
      CHECK(motor::outputPct() == 0, "profile didn't ramp out to neutral");
  } },

  { "hardware_stop_cuts_straight_to_neutral", [] {
      armed();
      tap(START_X, START_Y);
      step(3000);
      motor::stopNow(STOP_USER);               // BOOT / PWR button
      CHECK(!motor::busy() && motor::outputPct() == 0 && motor::pulseUs() == settings.escMidUs, "BOOT/PWR stop wasn't immediate");
      tap(START_X, START_Y);
      step(3000);
      motor::pause();
      step(50);
      motor::stopNow(STOP_USER);               // even part-way through a soft pause
      CHECK(motor::outputPct() == 0, "BOOT/PWR during a ramp-out didn't cut to neutral");
  } },

  { "resume_or_restart_during_ramp_out_carries_on", [] {
      armed();
      tap(START_X, START_Y);
      step(3000);
      motor::pause();
      step(100);
      bool dropped = false;
      motor::resume();
      for (int i = 0; i < 100; i++) { step(5); dropped |= motor::outputPct() == 0; }
      CHECK(!dropped && motor::outputPct() > 50, "resume part-way through the ramp-out dropped to neutral");
      motor::stop();
      step(100);
      motor::start();
      for (int i = 0; i < 100; i++) { step(5); dropped |= motor::outputPct() == 0; }
      CHECK(!dropped && motor::outputPct() > 50, "a new start part-way through the ramp-out dropped to neutral");
  } },

  { "jam_clearing_still_stops_sharply", [] {
      armed();
      tap(JAM_X, JAM_Y);
      for (int i = 0; i < 400 && motor::outputPct() == 0; i++) step(5);
      CHECK(motor::outputPct() != 0, "no jam burst");
      motor::stop();
      CHECK(motor::outputPct() == 0, "stop during a jam burst should cut straight to neutral (%d%%)", motor::outputPct());
  } },
};

// ---------------------------------------------------------------------------
static int runOne(const Test& t) {
  lv_init();
  lv_tick_set_cb(millis);
  lv_display_t* disp = lv_display_create(LCD_W, LCD_H);
  lv_display_set_flush_cb(disp, flushCb);
  lv_display_set_buffers(disp, drawBuf, nullptr, sizeof(drawBuf), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
  settingsLoad();
  motor::begin();
  uiBegin();
  displaySetBrightness(settings.brightness);   // as setup() does after the first frame
  step(20);
  t.fn();
  return fails;
}

static std::vector<std::string> monkeyNames;
int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  const int seeds = getenv("MONKEY_SEEDS") ? atoi(getenv("MONKEY_SEEDS")) : 12;
  const int actions = getenv("MONKEY_ACTIONS") ? atoi(getenv("MONKEY_ACTIONS")) : 1500;
  monkeyNames.reserve(seeds);   // names are referenced by pointer
  for (int sd = 1; sd <= seeds; sd++) {
    monkeyNames.push_back("monkey_seed_" + std::to_string(sd));
    tests.push_back({ monkeyNames.back().c_str(), [sd, actions] { monkey(sd, actions); } });
  }
  printf("Board: %s (%d px)\n\n", BOARD_NAME, LCD_W);
  int passed = 0, failed = 0;
  for (auto& t : tests) {
    if (argc > 1 && strcmp(argv[1], t.name) != 0) continue;
    printf("%-44s", t.name);
    pid_t pid = fork();
    if (pid == 0) {
      alarm(60);
      printf("\n");
      int f = runOne(t);
      _exit(f ? 1 : 0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (WIFSIGNALED(status)) printf("    CRASH/TIMEOUT (signal %d)\n", WTERMSIG(status));
    printf("    => %s\n", ok ? "pass" : "FAIL");
    ok ? passed++ : failed++;
  }
  printf("\n%d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
