#include "ui.h"
#include <Arduino.h>
#include <lvgl.h>
#include "config.h"
#include "display.h"
#include "motor.h"
#include "settings.h"

// The installed lv_conf.h must be the current one from extras/. With an old one
// LVGL can run out of memory at start-up and the board boot-loops.
#if !defined(PROJECT_LV_CONF_REV) || PROJECT_LV_CONF_REV < 3
#error "Outdated lv_conf.h: copy GrinderController/extras/lv_conf.h into your Arduino libraries folder again"
#endif
#if LV_USE_STDLIB_MALLOC == LV_STDLIB_BUILTIN && LV_MEM_SIZE < (128 * 1024U)
#error "lv_conf.h: the grinder UI needs a 128 KB LVGL memory pool on boards without PSRAM"
#endif

// The layout is designed for a 240 px round screen and scaled to the board's
// panel: S() turns design pixels into screen pixels (x1.94 on the 466 px AMOLED).
static constexpr int32_t S(int32_t v) { return v * LCD_W / 240; }
static constexpr int32_t CX = LCD_W / 2;   // screen centre (the screens are square)

// Fonts by design size. The AMOLED board uses the next sizes up; its big
// readouts are rendered from an embedded TrueType font at runtime, because
// LVGL's built-in fonts stop at 48 px.
#if defined(BOARD_AMOLED_175)
#define FONT_14 (&lv_font_montserrat_28)
#define FONT_16 (&lv_font_montserrat_32)
#define FONT_20 (&lv_font_montserrat_40)
#define FONT_28 (&lv_font_montserrat_48)
extern "C" const uint8_t font_montserrat_ttf[];
extern "C" const size_t font_montserrat_ttf_len;
static const lv_font_t* fontBig = nullptr;   // 48 px design size, created in uiBegin()
#else
#define FONT_14 (&lv_font_montserrat_14)
#define FONT_16 (&lv_font_montserrat_16)
#define FONT_20 (&lv_font_montserrat_20)
#define FONT_28 (&lv_font_montserrat_28)
static const lv_font_t* fontBig = &lv_font_montserrat_48;
#endif

// ---------------------------------------------------------------------------
// Palette: black and white, plus one user-selectable accent colour
// ---------------------------------------------------------------------------
static constexpr uint32_t C_BG      = 0x000000;
static constexpr uint32_t C_TEXT    = 0xFFFFFF;
static constexpr uint32_t C_DIM     = 0x8C8C8C;
static constexpr uint32_t C_TRACK   = 0x262626;
static constexpr uint32_t C_LINE    = 0x3A3A3A;
static constexpr uint32_t C_ROW     = 0x141414;
static constexpr uint32_t C_PRESSED = 0x2A2A2A;

static lv_style_t stScreen, stBtn, stBtnPressed, stBtnAccent, stAccentPressed, stBtnStop,
    stBtnDisabled, stAccentText, stAccentArc, stDim, stRow, stRowPressed, stPill;

// ---------------------------------------------------------------------------
// Screens and widgets
// ---------------------------------------------------------------------------
static lv_obj_t* curScr = nullptr;

static lv_obj_t *scrHome, *arcSpeed, *btnMode, *lblMode, *lblTime, *lblUnit, *lblSpeed,
    *btnStart, *lblStart, *btnGear, *btnStop, *btnJam;

static lv_obj_t *scrSettings, *settingsList;
static int curPage = -1;   // settings page on screen, -1 = the group list

static lv_obj_t *scrEdit, *edArc, *edTitle, *edValue, *edUnit, *edDoneLbl;
static const NumField* edF = nullptr;   // limits and units of the value being edited
static int* edTarget = nullptr;          // where the value is saved
static int edMin = 0;
static void (*edAfter)() = nullptr;      // runs after done instead of going back (a step's speed -> its time)
static char edTitleBuf[24];
static int edVal = 0;
static int edRepeat = 0;
static lv_obj_t* edReturn = nullptr;

static lv_obj_t *scrChoice, *chTitle, *chBtn[3], *chLbl[3];
static int chKind = 0;

static lv_obj_t* scrAccent;

static lv_obj_t* scrConfirm;

static lv_obj_t* scrSplash;
static uint32_t splashUntil = 0;

static const char* msgText = nullptr;
static uint32_t msgUntil = 0;
static uint32_t lastRunMs = 0;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static lv_color_t col(uint32_t rgb) { return lv_color_hex(rgb); }

static void setText(lv_obj_t* label, const char* text) {
  if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static void upperCopy(char* dst, size_t n, const char* src) {
  size_t i = 0;
  for (; src[i] && i + 1 < n; i++) dst[i] = toupper((unsigned char)src[i]);
  dst[i] = 0;
}

static void fmtTime(char* buf, size_t n, uint32_t ms) {
  unsigned ds = ms / 100;
  if (ds < 600) snprintf(buf, n, "%u.%u", ds / 10, ds % 10);
  else snprintf(buf, n, "%u:%02u", (unsigned)(ms / 60000), (unsigned)((ms / 1000) % 60));
}

// Longer spans for the runtime counter: "45 s", "12m 05s", "3h 07m"
static void fmtDuration(char* buf, size_t n, uint32_t ms) {
  const uint32_t sec = ms / 1000;
  if (sec < 60) snprintf(buf, n, "%u s", (unsigned)sec);
  else if (sec < 3600) snprintf(buf, n, "%um %02us", (unsigned)(sec / 60), (unsigned)(sec % 60));
  else snprintf(buf, n, "%uh %02um", (unsigned)(sec / 3600), (unsigned)((sec / 60) % 60));
}

static void fmtField(char* buf, size_t n, const NumField& f, int v, bool withUnit) {
  const char* unit = withUnit ? f.unit : "";
  const char* sep = (unit[0] && strcmp(unit, "%") != 0) ? " " : "";
  if (f.decimals) snprintf(buf, n, "%d.%d%s%s", v / 10, v % 10, sep, unit);
  else snprintf(buf, n, "%d%s%s", v, sep, unit);
}

static const char* unitLong(const NumField& f) {
  const char* u = f.unit;
  if (!strcmp(u, "s")) return "SECONDS";
  if (!strcmp(u, "%")) return "PERCENT";
  if (!strcmp(u, "us")) return "MICROSECONDS";
  if (&f == &NUM_FIELDS[F_JAM_CYCLES]) return "CYCLES";
  return "";
}

// Input guard: a touch that STARTS just after a screen change (the second tap
// of a double-tap) or while a list is still gliding (a tap to stop it) is
// ignored until the finger lifts, so it can't hit whatever is now under it.
static constexpr uint32_t GUARD_SCREEN_MS = 300;
static constexpr uint32_t GUARD_SCROLL_MS = 120;
static uint32_t guardUntil = 0;

static void guardInput(uint32_t ms) {
  const uint32_t t = millis() + ms;
  if ((int32_t)(t - guardUntil) > 0) guardUntil = t;
}

// Screen saving (see config.h): on, dimmed, or switched off
enum ScreenState { SCREEN_ON, SCREEN_DIM, SCREEN_OFF };
static ScreenState screenState = SCREEN_ON;

static void setScreenState(ScreenState st) {
  if (st == screenState) return;
  if (screenState == SCREEN_OFF) displaySleep(false);
  screenState = st;
  if (st == SCREEN_OFF) displaySleep(true);
  else displaySetBrightness(st == SCREEN_DIM ? min((int)DIM_BRIGHTNESS, settings.brightness) : settings.brightness);
}

static void onIndevPressed(lv_event_t* e) {
  lv_indev_t* indev = static_cast<lv_indev_t*>(lv_event_get_target(e));
  // The touch that wakes a switched-off screen only wakes it: you can't see what it would press
  const bool waking = screenState == SCREEN_OFF;
  if (!waking && (int32_t)(guardUntil - millis()) <= 0) return;
  lv_indev_wait_release(indev);
  lv_indev_stop_processing(indev);   // the widget never sees this press
}

// Drop the touch in progress: the rest of it is ignored until the finger lifts
static void abandonTouch() {
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i)) {
    lv_indev_reset(i, nullptr);
    lv_indev_wait_release(i);
  }
}

static void leftScreen(lv_obj_t* scr);

static void showScreen(lv_obj_t* scr) {
  if (scr == curScr) return;
  lv_obj_t* prev = curScr;
  curScr = scr;
  guardInput(GUARD_SCREEN_MS);
  lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_FADE_IN, 120, 0, false);
  if (prev) leftScreen(prev);
}

static lv_obj_t* makeScreen() {
  lv_obj_t* s = lv_obj_create(nullptr);
  lv_obj_add_style(s, &stScreen, 0);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  // A touch that starts on blank screen stays there, so a stray swipe can't
  // slide onto the dial and change the speed.
  lv_obj_add_flag(s, LV_OBJ_FLAG_PRESS_LOCK);
  return s;
}

static lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, const char* text, int x, int y) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, LV_ALIGN_CENTER, S(x), S(y));   // design units
  return l;
}

// Tap targets: sliding the finger off before lifting cancels the tap.
// (LVGL's default press lock would still "click" wherever the finger is lifted.)
static void tapTarget(lv_obj_t* o) { lv_obj_remove_flag(o, LV_OBJ_FLAG_PRESS_LOCK); }

static lv_obj_t* makeButton(lv_obj_t* parent, int w, int h, const char* text, const lv_font_t* font,
                            bool accent, lv_event_cb_t cb, void* user = nullptr) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  tapTarget(b);
  lv_obj_add_style(b, &stBtn, 0);
  if (accent) {
    lv_obj_add_style(b, &stBtnAccent, 0);
    lv_obj_add_style(b, &stAccentPressed, LV_STATE_PRESSED);
  } else {
    lv_obj_add_style(b, &stBtnPressed, LV_STATE_PRESSED);
  }
  lv_obj_set_size(b, S(w), S(h));                  // design units
  lv_obj_t* l = lv_label_create(b);
  lv_obj_set_style_text_font(l, font, 0);
  lv_label_set_text(l, text);
  lv_obj_center(l);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
  return b;
}

// 240 degree dial with the gap at the bottom
static lv_obj_t* makeDial(lv_obj_t* parent) {
  lv_obj_t* arc = lv_arc_create(parent);
  lv_obj_set_size(arc, S(232), S(232));
  lv_obj_center(arc);
  lv_arc_set_rotation(arc, 150);         // 240 degree ring, gap at the bottom
  lv_arc_set_bg_angles(arc, 0, 240);
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);   // display only: see attachDial()
  lv_obj_set_style_pad_all(arc, S(8), LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, S(12), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, col(C_TRACK), LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, S(12), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  lv_obj_add_style(arc, &stAccentArc, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(arc, col(C_TEXT), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(arc, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_pad_all(arc, S(4), LV_PART_KNOB);
  lv_obj_set_style_shadow_width(arc, 0, LV_PART_KNOB);
  lv_obj_set_style_border_width(arc, 0, LV_PART_KNOB);
  return arc;
}

// Dial input. LVGL's own arc dragging only guards gaps up to about 80 degrees:
// with our 120 degree gap a finger crossing it could sweep the value to the far
// end. So the dials take touches here instead:
//   - tap the ring to jump to that value
//   - drag to move it; while dragging the value can't leap, so if the finger
//     crosses the gap the value stays pinned at its end until the finger
//     comes back near it
static constexpr float DIAL_START = 150;   // screen degrees of the minimum end
static constexpr float DIAL_SPAN = 240;
static constexpr int DIAL_MAX_STEP_PCT = 15;

struct Dial {
  lv_obj_t* arc = nullptr;
  bool tracking = false;
  bool locked = false;         // value can't be changed (the home ring in Profile mode)
  void (*changed)(int value) = nullptr;
  void (*released)() = nullptr;
};
static Dial homeDial, editDial;

static int dialValueAt(const Dial& d, const lv_point_t& p, bool* onRing) {
  const float dx = p.x - (float)CX, dy = p.y - (float)CX;
  float rel = atan2f(dy, dx) * 180.0f / (float)PI - DIAL_START;
  while (rel < 0) rel += 360;
  while (rel >= 360) rel -= 360;
  const float dist = sqrtf(dx * dx + dy * dy);
  *onRing = dist >= S(86) && dist <= S(130) && (rel <= DIAL_SPAN + 10 || rel >= 350);   // ring is S(96)-S(108) out
  const int lo = lv_arc_get_min_value(d.arc), hi = lv_arc_get_max_value(d.arc);
  if (rel > DIAL_SPAN) return (rel - DIAL_SPAN < (360 - DIAL_SPAN) / 2) ? hi : lo;   // in the gap: nearest end
  return lo + (int)lroundf(rel / DIAL_SPAN * (hi - lo));
}

static void onDialTouch(lv_event_t* e) {
  Dial& d = *static_cast<Dial*>(lv_event_get_user_data(e));
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) {
    if (d.tracking && d.released) d.released();
    d.tracking = false;
    return;
  }
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  bool onRing;
  const int v = dialValueAt(d, p, &onRing);
  const int cur = lv_arc_get_value(d.arc);
  if (code == LV_EVENT_PRESSED) {
    d.tracking = onRing;               // presses off the ring do nothing
    if (!d.tracking) return;
  } else {
    if (!d.tracking) return;
    const int range = lv_arc_get_max_value(d.arc) - lv_arc_get_min_value(d.arc);
    if (abs(v - cur) > range * DIAL_MAX_STEP_PCT / 100) return;   // a leap: hold until the finger comes back
  }
  // A locked ring still takes the touch, so dragging it can't count as a swipe
  if (v == cur || d.locked) return;
  lv_arc_set_value(d.arc, v);
  if (d.changed) d.changed(v);
}

// A transparent full-screen layer just above the arc takes its touches.
// Call straight after makeDial() so later widgets stay on top of it.
static void attachDial(Dial& d, lv_obj_t* arc, void (*changed)(int), void (*released)()) {
  d.arc = arc;
  d.changed = changed;
  d.released = released;
  lv_obj_t* t = lv_obj_create(lv_obj_get_parent(arc));
  lv_obj_remove_style_all(t);
  lv_obj_set_size(t, LCD_W, LCD_H);
  lv_obj_center(t);
  lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
  const lv_event_code_t codes[] = { LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED,
                                    LV_EVENT_PRESS_LOST, LV_EVENT_INDEV_RESET };
  for (lv_event_code_t c : codes) lv_obj_add_event_cb(t, onDialTouch, c, &d);
}

// ---------------------------------------------------------------------------
// Styles
// ---------------------------------------------------------------------------
static void initStyles() {
  lv_style_init(&stScreen);
  lv_style_set_bg_color(&stScreen, col(C_BG));
  lv_style_set_bg_opa(&stScreen, LV_OPA_COVER);
  lv_style_set_text_color(&stScreen, col(C_TEXT));
  lv_style_set_text_font(&stScreen, FONT_16);

  lv_style_init(&stBtn);
  lv_style_set_radius(&stBtn, LV_RADIUS_CIRCLE);
  lv_style_set_bg_color(&stBtn, col(C_BG));
  lv_style_set_bg_opa(&stBtn, LV_OPA_COVER);
  lv_style_set_border_color(&stBtn, col(C_LINE));
  lv_style_set_border_width(&stBtn, S(2));
  lv_style_set_text_color(&stBtn, col(C_TEXT));

  lv_style_init(&stBtnPressed);
  lv_style_set_bg_color(&stBtnPressed, col(C_PRESSED));

  lv_style_init(&stBtnAccent);          // colour set in applyAccent()
  lv_style_set_border_width(&stBtnAccent, 0);
  lv_style_set_text_color(&stBtnAccent, col(C_BG));

  lv_style_init(&stAccentPressed);
  lv_style_set_opa(&stAccentPressed, LV_OPA_70);

  lv_style_init(&stBtnStop);            // running: white button, black stop icon
  lv_style_set_bg_color(&stBtnStop, col(C_TEXT));
  lv_style_set_text_color(&stBtnStop, col(C_BG));

  lv_style_init(&stBtnDisabled);
  lv_style_set_bg_color(&stBtnDisabled, col(C_TRACK));
  lv_style_set_text_color(&stBtnDisabled, col(C_DIM));

  lv_style_init(&stAccentText);
  lv_style_init(&stAccentArc);

  lv_style_init(&stDim);
  lv_style_set_text_color(&stDim, col(C_DIM));
  lv_style_set_text_font(&stDim, FONT_14);
  lv_style_set_text_letter_space(&stDim, S(2));

  lv_style_init(&stRow);
  lv_style_set_radius(&stRow, S(14));
  lv_style_set_bg_color(&stRow, col(C_ROW));
  lv_style_set_bg_opa(&stRow, LV_OPA_COVER);
  lv_style_set_pad_hor(&stRow, S(14));
  lv_style_set_text_color(&stRow, col(C_TEXT));

  lv_style_init(&stRowPressed);
  lv_style_set_bg_color(&stRowPressed, col(C_PRESSED));

  lv_style_init(&stPill);
  lv_style_set_radius(&stPill, LV_RADIUS_CIRCLE);
  lv_style_set_border_color(&stPill, col(C_LINE));
  lv_style_set_border_width(&stPill, S(1));
  lv_style_set_pad_hor(&stPill, S(12));
  lv_style_set_pad_ver(&stPill, S(6));
}

static void applyAccent() {
  const lv_color_t a = col(accentRgb());
  lv_style_set_bg_color(&stBtnAccent, a);
  // Black icons on light accents, white on dark ones (e.g. deep blue)
  lv_style_set_text_color(&stBtnAccent, lv_color_luminance(a) > 140 ? col(C_BG) : col(C_TEXT));
  lv_style_set_text_color(&stAccentText, a);
  lv_style_set_arc_color(&stAccentArc, a);
  lv_obj_report_style_change(&stBtnAccent);
  lv_obj_report_style_change(&stAccentText);
  lv_obj_report_style_change(&stAccentArc);
}

// ---------------------------------------------------------------------------
// Home screen
// ---------------------------------------------------------------------------
static void openEditor(const NumField* f, lv_obj_t* returnTo, int* target = nullptr, const char* title = nullptr,
                       void (*after)() = nullptr, bool next = false, int minV = -1);
static void openSettings(int focusPage = -1);
static void openPage(int page, bool fromHome = false, int focusRow = 0);
static void openProfile(int i, bool fromHome = false);

static void showMessage(const char* text) {
  msgText = text;
  msgUntil = millis() + 2500;
}

// The ring and the % under the readout show the dial speed, or in Profile mode
// the speed of the step that's running (step 1 before it starts). The profile
// sets the speed, so the ring can't be dragged then.
static void refreshSpeed() {
  const bool busy = motor::busy();
  const bool profile = (busy ? motor::activeMode() : settings.mode) == MODE_PROFILE;
  const int pct = profile ? (busy ? motor::stepPct() : activeProfile().steps[0].pct) : settings.speedPct;
  homeDial.locked = profile;
  if (lv_arc_get_value(arcSpeed) != pct) lv_arc_set_value(arcSpeed, pct);
  char buf[8];
  snprintf(buf, sizeof buf, "%d%%", pct);
  setText(lblSpeed, buf);
}

static void onSpeedChanged(int v) {
  settings.speedPct = v;   // 1-100% maps onto Min..Max power in motor.cpp
  refreshSpeed();
}

static bool grinding() {
  const MotorPhase ph = motor::phase();
  return ph == PH_RUN || ph == PH_PROFILE;
}

// Middle button: start, pause while grinding, resume when paused
static void onStart(lv_event_t*) {
  if (motor::isJamClear()) return;
  if (motor::isPaused()) motor::resume();
  else if (grinding()) motor::pause();
  else motor::start();
}

// Right-hand button while a grind is running or paused
static void onStop(lv_event_t*) { motor::stop(STOP_USER); }

// Left-hand jam button: tap = one jam-clear sequence (tap again to cancel),
// hold = keep clearing until let go. Mid-grind it pauses the grind first.
static void onJam(lv_event_t* e) {
  switch (lv_event_get_code(e)) {
    case LV_EVENT_SHORT_CLICKED:
      if (motor::isJamClear()) motor::endJamClear();
      else motor::startJamClear(false);
      break;
    case LV_EVENT_LONG_PRESSED:
      if (!motor::isJamClear()) motor::startJamClear(true);
      break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
      if (motor::isJamHold()) motor::endJamClear();
      break;
    default:
      break;
  }
}

static void onModeTap(lv_event_t*) {
  if (motor::busy()) return;
  settings.mode = (settings.mode + 1) % modeCount();   // Profile only when profiles are on
  msgText = nullptr;
  settingsSave();
}

static void onTimeTap(lv_event_t*) {
  if (grinding()) { motor::pause(); return; }   // a big target to pause quickly
  if (motor::busy() || !motor::armed()) return;
  if (settings.mode == MODE_TIMED) openEditor(&NUM_FIELDS[F_TIMED], scrHome);
  else if (settings.mode == MODE_PROFILE) openProfile(settings.activeProfile, true);   // its steps
  else openEditor(&NUM_FIELDS[F_AUTOSTOP], scrHome);
}

static void onGear(lv_event_t*) {
  if (!motor::busy()) openSettings();
}

// Swipe up anywhere on the home screen opens settings too. Not while a grind
// is under way, and not when the movement is really a drag of the speed ring.
static void onHomeGesture(lv_event_t*) {
  lv_indev_t* indev = lv_indev_active();
  if (lv_indev_get_gesture_dir(indev) != LV_DIR_TOP || homeDial.tracking || motor::busy()) return;
  lv_indev_wait_release(indev);   // the lift-off mustn't also tap whatever the swipe started on
  openSettings();
}

static void buildHome() {
  scrHome = makeScreen();
  lv_obj_add_event_cb(scrHome, onHomeGesture, LV_EVENT_GESTURE, nullptr);

  arcSpeed = makeDial(scrHome);
  lv_arc_set_range(arcSpeed, 0, 100);
  lv_arc_set_value(arcSpeed, settings.speedPct);
  attachDial(homeDial, arcSpeed, onSpeedChanged, [] { settingsSave(); });

  // Bottom row in the ring's gap: jam (left), start/pause (middle), settings or stop (right)
  btnGear = makeButton(scrHome, 40, 40, LV_SYMBOL_SETTINGS, FONT_20, false, onGear);
  lv_obj_set_style_border_width(btnGear, 0, 0);
  lv_obj_set_style_text_color(btnGear, col(C_DIM), 0);
  lv_obj_align(btnGear, LV_ALIGN_CENTER, S(58), S(80));

  btnStop = makeButton(scrHome, 40, 40, LV_SYMBOL_STOP, FONT_16, false, onStop);
  lv_obj_set_style_border_color(btnStop, col(C_TEXT), 0);
  lv_obj_align(btnStop, LV_ALIGN_CENTER, S(58), S(80));
  lv_obj_add_flag(btnStop, LV_OBJ_FLAG_HIDDEN);

  btnJam = makeButton(scrHome, 40, 40, LV_SYMBOL_REFRESH, FONT_20, false, nullptr);
  lv_obj_set_style_border_width(btnJam, 0, 0);
  lv_obj_set_style_text_color(btnJam, col(C_DIM), 0);
  lv_obj_add_style(btnJam, &stAccentText, LV_STATE_CHECKED);   // lit while clearing
  lv_obj_align(btnJam, LV_ALIGN_CENTER, S(-58), S(80));
  const lv_event_code_t jamCodes[] = { LV_EVENT_SHORT_CLICKED, LV_EVENT_LONG_PRESSED, LV_EVENT_RELEASED,
                                       LV_EVENT_PRESS_LOST };
  for (lv_event_code_t c : jamCodes) lv_obj_add_event_cb(btnJam, onJam, c, nullptr);

  btnMode = lv_button_create(scrHome);
  tapTarget(btnMode);
  lv_obj_remove_style_all(btnMode);
  lv_obj_add_style(btnMode, &stPill, 0);
  lv_obj_add_style(btnMode, &stBtnPressed, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(btnMode, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_size(btnMode, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_min_width(btnMode, S(110), 0);   // same size target whatever the text
  lv_obj_align(btnMode, LV_ALIGN_CENTER, 0, S(-62));
  lv_obj_set_ext_click_area(btnMode, S(10));   // the pill itself is small for a fingertip
  lv_obj_add_event_cb(btnMode, onModeTap, LV_EVENT_CLICKED, nullptr);
  lblMode = lv_label_create(btnMode);
  lv_obj_center(lblMode);
  lv_obj_add_style(lblMode, &stDim, 0);
  lv_obj_set_style_text_color(lblMode, col(C_TEXT), 0);
  lv_label_set_text(lblMode, "");

  lblTime = makeLabel(scrHome, fontBig, "0.0", 0, -18);
  lv_obj_add_flag(lblTime, LV_OBJ_FLAG_CLICKABLE);
  tapTarget(lblTime);
  lv_obj_set_ext_click_area(lblTime, S(4));    // leaves room for the mode pill above
  lv_obj_add_event_cb(lblTime, onTimeTap, LV_EVENT_CLICKED, nullptr);

  lblUnit = makeLabel(scrHome, FONT_14, "", 0, 16);
  lv_obj_add_style(lblUnit, &stDim, 0);

  lblSpeed = makeLabel(scrHome, FONT_28, "", 0, 44);
  lv_obj_add_style(lblSpeed, &stAccentText, 0);

  btnStart = makeButton(scrHome, 52, 52, LV_SYMBOL_PLAY, FONT_20, true, onStart);
  lv_obj_add_style(btnStart, &stBtnStop, LV_STATE_CHECKED);
  lv_obj_add_style(btnStart, &stBtnDisabled, LV_STATE_DISABLED);
  lv_obj_align(btnStart, LV_ALIGN_CENTER, 0, S(88));
  lblStart = lv_obj_get_child(btnStart, 0);

  refreshSpeed();
}

static void homeRefresh() {
  char buf[24];
  const MotorPhase ph = motor::phase();
  const bool busy = motor::busy();
  const bool jam = busy && motor::isJamClear();
  const int mode = busy ? motor::activeMode() : settings.mode;

  // Mode pill / status
  if (ph == PH_ARMING) {
    setText(lblMode, "ARMING");
  } else if (jam) {
    setText(lblMode, "JAM CLEAR");
  } else if (motor::isPaused()) {
    setText(lblMode, "PAUSED");
  } else if (motor::isPurging()) {
    setText(lblMode, "PURGE");
  } else if (!busy && msgText && (int32_t)(msgUntil - millis()) > 0) {
    setText(lblMode, msgText);
  } else if (mode == MODE_PROFILE) {
    char name[16];
    profileName(activeProfile(), name, sizeof name);
    upperCopy(buf, sizeof buf, name);
    setText(lblMode, buf);
  } else {
    upperCopy(buf, sizeof buf, modeName(mode));
    setText(lblMode, buf);
  }

  // Big readout
  if (jam) {
    if (motor::steps()) snprintf(buf, sizeof buf, "%d/%d", motor::step(), motor::steps());
    else snprintf(buf, sizeof buf, "%d", motor::step());   // held: counts up
    setText(lblTime, buf);
    setText(lblUnit, "CYCLE");
  } else if (mode == MODE_PROFILE) {
    fmtTime(buf, sizeof buf, busy ? motor::remainingMs() + 99 : profileTotalMs(activeProfile()));
    setText(lblTime, buf);
    const int n = activeProfile().count;
    if (busy) snprintf(buf, sizeof buf, "STEP %d/%d", motor::step(), motor::steps());
    else snprintf(buf, sizeof buf, "%d STEP%s", n, n == 1 ? "" : "S");
    setText(lblUnit, buf);
  } else if (mode == MODE_TIMED) {
    fmtTime(buf, sizeof buf, busy ? motor::remainingMs() + 99 : (uint32_t)settings.timedDs * 100);
    setText(lblTime, buf);
    setText(lblUnit, busy ? "REMAINING" : "SECONDS");
  } else {
    fmtTime(buf, sizeof buf, busy ? motor::elapsedMs() : lastRunMs);
    setText(lblTime, buf);
    setText(lblUnit, busy ? "ELAPSED" : (lastRunMs ? "LAST RUN" : "SECONDS"));
  }

  // Middle: start (idle), pause (grinding), resume (paused). Greyed while arming or clearing.
  const bool showPause = grinding() || jam;
  if (ph == PH_ARMING || jam || motor::isPurging()) lv_obj_add_state(btnStart, LV_STATE_DISABLED);
  else lv_obj_remove_state(btnStart, LV_STATE_DISABLED);
  if (showPause) lv_obj_add_state(btnStart, LV_STATE_CHECKED);
  else lv_obj_remove_state(btnStart, LV_STATE_CHECKED);
  setText(lblStart, showPause ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);

  // Right: settings when idle, stop while a grind or jam clear is under way
  if (busy) {
    lv_obj_add_flag(btnGear, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(btnStop, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_remove_flag(btnGear, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(btnStop, LV_OBJ_FLAG_HIDDEN);
  }

  // Left: the jam button lights up while clearing
  if (jam) lv_obj_add_state(btnJam, LV_STATE_CHECKED);
  else lv_obj_remove_state(btnJam, LV_STATE_CHECKED);

  refreshSpeed();
}

static bool pageFromHome = false;   // the page was opened from the home readout: back goes home

static void goHome() {
  displaySetBrightness(settings.brightness);   // undo any brightness preview
  curPage = -1;
  pageFromHome = false;
  refreshSpeed();
  showScreen(scrHome);
}

// ---------------------------------------------------------------------------
// Settings: a list of groups, each opening its own page
// ---------------------------------------------------------------------------
enum ItemKind {
  IK_NUM, IK_MODE, IK_EXTSW, IK_PURGE, IK_JAMREV, IK_DIR, IK_ACCENT, IK_TOGGLE, IK_STAT,
  IK_PROFILE, IK_NEW_PROFILE, IK_USE_PROFILE, IK_STEP, IK_ADD_STEP, IK_DEL_PROFILE,
  IK_ACT_JAM, IK_ACT_RESET, IK_RESET_COUNTER, IK_BACK, IK_INFO, IK_PAGE
};

// On/Off switches (IK_TOGGLE rows; field indexes this table)
enum { T_PROFILES, T_SMOOTH, T_RUNTIME, T_SECRET };
static int Settings::* const TOGGLES[] = {
  &Settings::profilesOn, &Settings::smoothSteps, &Settings::runtimeOn, &Settings::secret,
};

struct MenuItem {
  ItemKind kind;
  int field = 0;               // NumField id, page index for IK_PAGE, profile, step, toggle or stat index
  const char* label = nullptr;
  lv_obj_t* value = nullptr;
  lv_obj_t* row = nullptr;
};

static constexpr int PG_PROFILES = 0;   // first in the group list, while profiles are on

// Rows that only apply to one grind mode are hidden in the others, and the
// experimental extras only show while the feature they belong to is on
static bool rowVisible(const MenuItem& m) {
  switch (m.kind) {
    case IK_PAGE:          return m.field != PG_PROFILES || settings.profilesOn;
    case IK_NUM:           return m.field == F_TIMED ? settings.mode == MODE_TIMED
                                : m.field == F_PURGE_TIME ? settings.purge != PURGE_OFF : true;
    case IK_TOGGLE:        return m.field != T_SMOOTH || settings.profilesOn;
    case IK_STAT:
    case IK_RESET_COUNTER: return settings.runtimeOn;
    default:               return true;
  }
}

static MenuItem grindItems[] = {
  { IK_MODE, 0, "Mode" },
  { IK_NUM,  F_TIMED },
};
static MenuItem motorItems[] = {
  { IK_DIR,   0, "Reverse motor" },
  { IK_NUM,   F_MIN_POWER },
  { IK_NUM,   F_MAX_POWER },
  { IK_NUM,   F_RAMP },
  { IK_NUM,   F_AUTOSTOP },
  { IK_EXTSW, 0, "Start switch" },
};
static MenuItem jamItems[] = {
  { IK_ACT_JAM, 0, LV_SYMBOL_REFRESH "  Clear jam now" },
  { IK_NUM,     F_JAM_POWER },
  { IK_JAMREV,  0, "Jam reverse" },
  { IK_NUM,     F_JAM_REV },
  { IK_NUM,     F_JAM_FWD },
  { IK_NUM,     F_JAM_CYCLES },
};
static MenuItem displayItems[] = {
  { IK_ACCENT, 0, "Accent" },
  { IK_NUM,    F_BRIGHTNESS },
};
static MenuItem escItems[] = {
  { IK_NUM, F_ESC_MIN },
  { IK_NUM, F_ESC_MID },
  { IK_NUM, F_ESC_MAX },
  { IK_NUM, F_ESC_DEADBAND },
};
static MenuItem expItems[] = {
  { IK_TOGGLE,        T_PROFILES, "Profiles" },
  { IK_TOGGLE,        T_SMOOTH,   "Smooth steps" },
  { IK_PURGE,         0,          "Purge" },
  { IK_NUM,           F_PURGE_TIME },
  { IK_TOGGLE,        T_RUNTIME,  "Runtime" },
  { IK_STAT,          0,          "Motor time" },
  { IK_STAT,          1,          "Grinds" },
  { IK_RESET_COUNTER, 0,          "Reset counter" },
  { IK_TOGGLE,        T_SECRET,   "Secret feature" },
};
// The two profile pages work out their rows each time they open (see buildPage)
static MenuItem profileListItems[MAX_PROFILES + 1];
static MenuItem profileItems[MAX_STEPS + 3];
static MenuItem systemItems[] = {
  { IK_ACT_RESET, 0, "Reset settings" },
  { IK_INFO,      0, "Firmware v" FIRMWARE_VERSION },
};

struct MenuPage {
  const char* title;
  const char* hint;            // shown under the title in the group list
  MenuItem* items;
  int count;
  lv_obj_t* scr;
  lv_obj_t* list;
};
#define MENU_PAGE(title, hint, items) { title, hint, items, (int)(sizeof(items) / sizeof(items[0])), nullptr, nullptr }
static MenuPage pages[] = {
  { "Profiles", "Choose, add, edit", profileListItems, 0, nullptr, nullptr },
  MENU_PAGE("Grind",      "Mode, run time",      grindItems),
  MENU_PAGE("Motor",      "Direction, power",    motorItems),
  MENU_PAGE("Jam clear",  "Unjam now, timing",   jamItems),
  MENU_PAGE("Display",    "Colour, brightness",  displayItems),
  MENU_PAGE("ESC signal", "Calibration",         escItems),
  MENU_PAGE("Experimental", "Try new features",  expItems),
  MENU_PAGE("System",     "Reset, version",      systemItems),
  { "Profile", nullptr, profileItems, 0, nullptr, nullptr },   // one profile: opened from Profiles, not listed
};
static constexpr int PAGE_COUNT = sizeof(pages) / sizeof(pages[0]);
static constexpr int PG_PROFILE = PAGE_COUNT - 1;
static constexpr int LISTED_PAGES = PAGE_COUNT - 1;   // pages with a row in the group list
static MenuItem pageLinks[LISTED_PAGES];
static MenuItem backItem = { IK_BACK, 0, LV_SYMBOL_LEFT "  Back" };
static constexpr uint32_t FIRST_ROW = 2;   // list children: header, Back, then rows

static int edProfile = 0;     // profile on the Profile page
static int edStep = 0;        // step being edited
static int lastRow = 0;       // row last tapped on a page: where to come back to

static void openChoice(int kind);
static void openAccent();
static void openConfirm(const char* text, const char* ok, void (*action)());

static void refreshItem(MenuItem& m) {
  char buf[24];
  if (m.row) {
    if (rowVisible(m)) lv_obj_remove_flag(m.row, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(m.row, LV_OBJ_FLAG_HIDDEN);
  }
  if (!m.value) return;
  switch (m.kind) {
    case IK_NUM:    fmtField(buf, sizeof buf, NUM_FIELDS[m.field], settings.*(NUM_FIELDS[m.field].field), true); break;
    case IK_MODE:   snprintf(buf, sizeof buf, "%s", modeName(settings.mode)); break;
    case IK_EXTSW:  snprintf(buf, sizeof buf, "%s", extSwitchName(settings.extSwitch)); break;
    case IK_JAMREV: snprintf(buf, sizeof buf, "%s", settings.jamReverse ? "On" : "Off"); break;
    case IK_DIR:    snprintf(buf, sizeof buf, "%s", settings.invertDir ? "On" : "Off"); break;
    case IK_PURGE:  snprintf(buf, sizeof buf, "%s", purgeName(settings.purge)); break;
    case IK_TOGGLE: snprintf(buf, sizeof buf, "%s", settings.*TOGGLES[m.field] ? "On" : "Off"); break;
    case IK_STAT:
      if (m.field == 1) snprintf(buf, sizeof buf, "%u", (unsigned)counters.grinds);
      else fmtDuration(buf, sizeof buf, counters.motorMs);
      break;
    case IK_PROFILE: {   // total time, ticked if it's the one Profile mode runs
      char t[12];
      const uint32_t ms = profileTotalMs(profiles.list[m.field]);
      fmtTime(t, sizeof t, ms);
      snprintf(buf, sizeof buf, "%s%s%s", m.field == settings.activeProfile ? LV_SYMBOL_OK "  " : "", t,
               ms < 60000 ? " s" : "");
      break;
    }
    case IK_STEP: {      // "30% 10.0 s"
      const ProfileStep& st = profiles.list[edProfile].steps[m.field];
      char t[12];
      fmtField(t, sizeof t, STEP_TIME_FIELD, st.ds, true);
      snprintf(buf, sizeof buf, "%d%% %s", st.pct, t);
      break;
    }
    default: return;
  }
  setText(m.value, buf);
}

static void refreshMenuValues() {
  for (MenuItem& m : pageLinks) refreshItem(m);
  for (int p = 0; p < PAGE_COUNT; p++)
    for (int i = 0; i < pages[p].count; i++) refreshItem(pages[p].items[i]);
}

// Fade rows towards the top and bottom of the round screen
static void fadeRows(lv_obj_t* list) {
  lv_area_t la;
  lv_obj_get_coords(list, &la);
  const int32_t cy = (la.y1 + la.y2) / 2;
  const uint32_t n = lv_obj_get_child_count(list);
  for (uint32_t i = 0; i < n; i++) {
    lv_obj_t* c = lv_obj_get_child(list, i);
    lv_area_t a;
    lv_obj_get_coords(c, &a);
    const int32_t d = LV_ABS((a.y1 + a.y2) / 2 - cy);
    const lv_opa_t opa = (lv_opa_t)(d >= S(115) ? 30 : 255 - d * 225 / S(115));
    if (lv_obj_get_style_opa(c, 0) != opa) lv_obj_set_style_opa(c, opa, 0);   // unchanged rows aren't redrawn
  }
}

// Scroll a list so one of its rows sits in the middle of the screen
static void centreOn(lv_obj_t* list, uint32_t childIndex) {
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, 0, LV_ANIM_OFF);
  lv_obj_update_layout(list);
  lv_obj_t* c = lv_obj_get_child(list, childIndex);
  while (c && childIndex > 1 && lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) c = lv_obj_get_child(list, --childIndex);
  if (c) {
    lv_area_t la, ca;
    lv_obj_get_coords(list, &la);
    lv_obj_get_coords(c, &ca);
    lv_obj_scroll_to_y(list, (ca.y1 + ca.y2) / 2 - (la.y1 + la.y2) / 2, LV_ANIM_OFF);
  }
  fadeRows(list);
}

static void onMenuScroll(lv_event_t* e) {
  guardInput(GUARD_SCROLL_MS);
  fadeRows(lv_event_get_current_target_obj(e));
}

// Back from a page goes to the group list; back from the group list goes home
// (and so does back from a page that was opened from the home screen)
static void menuBack() {
  if (curPage < 0 || pageFromHome) goHome();
  else if (curPage == PG_PROFILE) openPage(PG_PROFILES, false, edProfile);   // back to the list, on this profile
  else openSettings(curPage);
}

static void newProfile();
static void useProfile();
static void editStep(int s);
static void addStep();
static void confirmDeleteProfile();
static void resetSettings();
static void resetCounter();

// Re-show the page after a change that hides or shows rows
static void refreshPage() {
  refreshMenuValues();
  lv_obj_update_layout(pages[curPage].list);
  fadeRows(pages[curPage].list);
}

static void onMenuClick(lv_event_t* e) {
  MenuItem* m = static_cast<MenuItem*>(lv_event_get_user_data(e));
  if (curPage >= 0)
    for (int i = 0; i < pages[curPage].count; i++)
      if (&pages[curPage].items[i] == m) lastRow = i;
  switch (m->kind) {
    case IK_BACK:        menuBack(); break;
    case IK_PAGE:        openPage(m->field); break;
    case IK_NUM:         openEditor(&NUM_FIELDS[m->field], pages[curPage].scr); break;
    case IK_MODE:
    case IK_EXTSW:
    case IK_PURGE:       openChoice(m->kind); break;
    case IK_JAMREV:      settings.jamReverse ^= 1; settingsSave(); refreshMenuValues(); break;
    case IK_DIR:         settings.invertDir ^= 1; settingsSave(); refreshMenuValues(); break;
    case IK_TOGGLE:      settings.*TOGGLES[m->field] ^= 1; settingsSave(); refreshPage(); break;   // profiles off: Manual
    case IK_PROFILE:     openProfile(m->field); break;
    case IK_NEW_PROFILE: newProfile(); break;
    case IK_USE_PROFILE: useProfile(); break;
    case IK_STEP:        editStep(m->field); break;
    case IK_ADD_STEP:    addStep(); break;
    case IK_DEL_PROFILE: confirmDeleteProfile(); break;
    case IK_ACCENT:      openAccent(); break;
    case IK_ACT_JAM:     goHome(); motor::startJamClear(); break;
    case IK_ACT_RESET:   openConfirm("Reset all settings\nto defaults?", "Reset", resetSettings); break;
    case IK_RESET_COUNTER: openConfirm("Reset the runtime\ncounter to zero?", "Reset", resetCounter); break;
    default: break;
  }
}

// Swipe right = back. wait_release stops the swipe's lift-off also counting
// as a tap on whatever row it started on.
static bool swipedRight() {
  lv_indev_t* indev = lv_indev_active();
  if (lv_indev_get_gesture_dir(indev) != LV_DIR_RIGHT) return false;
  lv_indev_wait_release(indev);
  return true;
}

static void onMenuGesture(lv_event_t*) {
  if (swipedRight()) menuBack();
}

static lv_obj_t* makeMenu(lv_obj_t** listOut) {
  lv_obj_t* scr = makeScreen();
  lv_obj_add_event_cb(scr, onMenuGesture, LV_EVENT_GESTURE, nullptr);

  lv_obj_t* list = lv_obj_create(scr);
  lv_obj_remove_style_all(list);
  lv_obj_set_size(list, LCD_W, LCD_H);
  lv_obj_center(list);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_ver(list, S(100), 0);
  lv_obj_set_style_pad_row(list, S(6), 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scroll_snap_y(list, LV_SCROLL_SNAP_CENTER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(list, onMenuScroll, LV_EVENT_SCROLL, nullptr);
  *listOut = list;
  return scr;
}

static void addLabel(lv_obj_t* list, const char* text, bool header) {
  lv_obj_t* l = lv_label_create(list);
  lv_obj_add_style(l, &stDim, 0);
  lv_label_set_text(l, text);
  lv_obj_remove_flag(l, LV_OBJ_FLAG_SNAPPABLE);
  if (!header) lv_obj_set_style_text_letter_space(l, 0, 0);
}

static void addRow(lv_obj_t* list, MenuItem& m) {
  if (m.kind == IK_NUM) m.label = NUM_FIELDS[m.field].title;
  if (m.kind == IK_INFO) { addLabel(list, m.label, false); return; }

  lv_obj_t* row = lv_button_create(list);
  tapTarget(row);
  lv_obj_remove_style_all(row);
  lv_obj_add_style(row, &stRow, 0);
  lv_obj_add_style(row, &stRowPressed, LV_STATE_PRESSED);
  lv_obj_set_size(row, S(184), S(m.kind == IK_PAGE ? 54 : 40));
  lv_obj_add_event_cb(row, onMenuClick, LV_EVENT_CLICKED, &m);
  m.row = row;

  lv_obj_t* name = lv_label_create(row);
  lv_label_set_text(name, m.label);

  if (m.kind == IK_PAGE) {     // group: title, hint underneath, chevron
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 0, S(8));
    lv_obj_t* hint = lv_label_create(row);
    lv_obj_add_style(hint, &stDim, 0);
    lv_obj_set_style_text_letter_space(hint, 0, 0);
    lv_label_set_text(hint, pages[m.field].hint);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 0, S(-8));
    lv_obj_t* chev = lv_label_create(row);
    lv_obj_add_style(chev, &stAccentText, 0);
    lv_label_set_text(chev, LV_SYMBOL_RIGHT);
    lv_obj_align(chev, LV_ALIGN_RIGHT_MID, 0, 0);
    return;
  }

  // Actions: centred, the ones that go somewhere new in the accent colour
  const bool accentAction = m.kind == IK_ACT_JAM || m.kind == IK_NEW_PROFILE || m.kind == IK_USE_PROFILE ||
                            m.kind == IK_ADD_STEP;
  if (accentAction || m.kind == IK_BACK || m.kind == IK_ACT_RESET || m.kind == IK_RESET_COUNTER ||
      m.kind == IK_DEL_PROFILE) {
    lv_obj_center(name);
    if (accentAction) lv_obj_add_style(name, &stAccentText, 0);
    return;
  }
  lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);

  if (m.kind == IK_ACCENT) {
    lv_obj_t* sw = lv_obj_create(row);
    lv_obj_remove_style_all(sw);
    lv_obj_add_style(sw, &stBtn, 0);
    lv_obj_add_style(sw, &stBtnAccent, 0);
    lv_obj_set_size(sw, S(18), S(18));
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_remove_flag(sw, LV_OBJ_FLAG_CLICKABLE);
    return;
  }

  m.value = lv_label_create(row);
  lv_obj_add_style(m.value, &stAccentText, 0);
  lv_obj_align(m.value, LV_ALIGN_RIGHT_MID, 0, 0);
}

// A page's header, Back, then its rows
static void fillPage(int p) {
  MenuPage& pg = pages[p];
  char title[24];
  upperCopy(title, sizeof title, pg.title);
  addLabel(pg.list, title, true);
  addRow(pg.list, backItem);
  for (int i = 0; i < pg.count; i++) addRow(pg.list, pg.items[i]);
}

// Pages are built when they open and their rows freed after leaving, so only one
// page at a time takes up LVGL memory (it's tight on the board without PSRAM).
// The two profile pages also work out their rows from the profiles each time.
// Never rebuilt while on screen: a row mustn't be deleted in its own click handler.
static char profileNames[MAX_PROFILES][16];
static char profileTitle[16];
static const char* const STEP_LABELS[MAX_STEPS] = {
  "Step 1", "Step 2", "Step 3", "Step 4", "Step 5", "Step 6", "Step 7", "Step 8", "Step 9", "Step 10",
};

// Done just after the current event, as the tap that left may be on one of its rows
static void emptyPage(void* ud) {
  MenuPage& pg = pages[(int)(intptr_t)ud];
  if (curScr == pg.scr) return;   // back on it already
  for (int i = 0; i < pg.count; i++) pg.items[i].row = pg.items[i].value = nullptr;
  lv_obj_clean(pg.list);
}

static void leftScreen(lv_obj_t* scr) {
  for (int p = 0; p < PAGE_COUNT; p++)
    if (scr == pages[p].scr) lv_async_call(emptyPage, (void*)(intptr_t)p);
}

static void buildPage(int page) {
  MenuPage& pg = pages[page];
  lv_obj_clean(pg.list);
  int n = 0;
  if (page == PG_PROFILES) {
    for (int i = 0; i < profiles.count; i++) {
      profileName(profiles.list[i], profileNames[i], sizeof profileNames[i]);
      pg.items[n++] = { IK_PROFILE, i, profileNames[i] };
    }
    if (profiles.count < MAX_PROFILES) pg.items[n++] = { IK_NEW_PROFILE, 0, LV_SYMBOL_PLUS "  New profile" };
    pg.count = n;
  } else if (page == PG_PROFILE) {
    const Profile& p = profiles.list[edProfile];
    profileName(p, profileTitle, sizeof profileTitle);
    pg.title = profileTitle;
    pg.items[n++] = { IK_USE_PROFILE, 0, "Use this profile" };
    for (int s = 0; s < p.count; s++) pg.items[n++] = { IK_STEP, s, STEP_LABELS[s] };
    if (p.count < MAX_STEPS) pg.items[n++] = { IK_ADD_STEP, 0, LV_SYMBOL_PLUS "  Add step" };
    if (profiles.count > 1) pg.items[n++] = { IK_DEL_PROFILE, 0, "Delete profile" };
    pg.count = n;
  }
  fillPage(page);
}

static void buildSettings() {
  scrSettings = makeMenu(&settingsList);
  addLabel(settingsList, "SETTINGS", true);
  addRow(settingsList, backItem);
  for (int p = 0; p < LISTED_PAGES; p++) {
    pageLinks[p] = { IK_PAGE, p, pages[p].title };
    addRow(settingsList, pageLinks[p]);
  }

  for (int p = 0; p < PAGE_COUNT; p++) pages[p].scr = makeMenu(&pages[p].list);   // filled when opened
  refreshMenuValues();
}

// Group list, with the group we came from (or the first one showing) in the middle
static void openSettings(int focusPage) {
  curPage = -1;
  pageFromHome = false;
  refreshMenuValues();                 // the Profiles group comes and goes
  showScreen(scrSettings);
  if (focusPage < 0) focusPage = settings.profilesOn ? PG_PROFILES : PG_PROFILES + 1;
  centreOn(settingsList, FIRST_ROW + focusPage);
}

static void openPage(int page, bool fromHome, int focusRow) {
  curPage = page;
  pageFromHome = fromHome;
  buildPage(page);
  refreshMenuValues();
  showScreen(pages[page].scr);
  centreOn(pages[page].list, FIRST_ROW + constrain(focusRow, 0, pages[page].count - 1));
}

// ---------------------------------------------------------------------------
// Profiles
// ---------------------------------------------------------------------------
static void backToMenu();

static void openProfile(int i, bool fromHome) {
  edProfile = i;
  openPage(PG_PROFILE, fromHome, fromHome ? 1 : 0);   // from home: straight to the steps
}

static void newProfile() {
  const int i = profileAdd();
  if (i < 0) return;
  profilesSave();
  settingsSave();          // the active profile's index may have moved
  openProfile(i);
}

static void useProfile() {
  settings.activeProfile = edProfile;
  settings.mode = MODE_PROFILE;
  settingsSave();
  goHome();
}

// Editing a step: its speed, then (arrow) its time. A time of 0 removes it.
// A new step is edited on the side and only joins the profile once its time is
// set, so a run started half-way through (by the start switch) never sees it.
static ProfileStep newStep;
static bool stepAdding = false;

static ProfileStep& editedStep() { return stepAdding ? newStep : profiles.list[edProfile].steps[edStep]; }

static void editStepTime();
static void finishStep();

static void editStepSpeed() {
  snprintf(edTitleBuf, sizeof edTitleBuf, "Step %d speed", edStep + 1);
  openEditor(&STEP_PCT_FIELD, pages[PG_PROFILE].scr, &editedStep().pct, edTitleBuf, editStepTime, true);
}

static void editStepTime() {
  if (!stepAdding) profilesSave();   // the new speed stays even if the time is cancelled
  const Profile& p = profiles.list[edProfile];
  snprintf(edTitleBuf, sizeof edTitleBuf, "Step %d time", edStep + 1);
  openEditor(&STEP_TIME_FIELD, pages[PG_PROFILE].scr, &editedStep().ds, edTitleBuf, finishStep, false,
             (stepAdding || p.count > 1) ? 0 : 1);   // a profile's only step can't be removed
}

static void finishStep() {
  Profile& p = profiles.list[edProfile];
  if (stepAdding) {
    if (newStep.ds > 0 && p.count < MAX_STEPS) p.steps[p.count++] = newStep;
  } else if (p.steps[edStep].ds == 0) {
    profileRemoveStep(p, edStep);
  }
  stepAdding = false;
  profilesSave();
  backToMenu();
}

static void editStep(int s) {
  stepAdding = false;
  edStep = s;
  editStepSpeed();
}

static void addStep() {
  const Profile& p = profiles.list[edProfile];
  if (p.count >= MAX_STEPS) return;
  newStep = p.steps[p.count - 1];   // starts as a copy of the last step
  stepAdding = true;
  edStep = p.count;
  editStepSpeed();
}

static char confirmText[32];

static void deleteProfile() {
  profileDelete(edProfile);
  profilesSave();
  settingsSave();          // the active profile's index may have moved
  edProfile = min(edProfile, profiles.count - 1);
  openPage(PG_PROFILES, false, edProfile);
}

static void confirmDeleteProfile() {
  char name[16];
  profileName(profiles.list[edProfile], name, sizeof name);
  snprintf(confirmText, sizeof confirmText, "Delete %s?", name);
  openConfirm(confirmText, "Delete", deleteProfile);
}

// Back to the page an editor or picker was opened from
static void backToMenu() {
  if (curPage < 0) openSettings(-1);
  else openPage(curPage, pageFromHome, lastRow);   // rebuilt, on the row last tapped
}

// ---------------------------------------------------------------------------
// Number editor (dial + / - and done)
// ---------------------------------------------------------------------------
static void edSet(int v, bool moveArc) {
  const NumField& f = *edF;
  v = constrain(v, edMin, f.max);
  v = edMin + ((v - edMin + f.step / 2) / f.step) * f.step;
  if (v > f.max) v = f.max;
  edVal = v;
  if (moveArc) lv_arc_set_value(edArc, v);
  char buf[16];
  fmtField(buf, sizeof buf, f, v, false);
  setText(edValue, buf);
  if (v == 0 && &f == &STEP_TIME_FIELD) setText(edUnit, "REMOVES STEP");
  else if (v == 0 && &f == &STEP_PCT_FIELD) setText(edUnit, "MOTOR OFF");
  else setText(edUnit, unitLong(f));
  if (&f == &NUM_FIELDS[F_BRIGHTNESS]) displaySetBrightness(v);   // live preview
}


static void onEdStep(lv_event_t* e) {
  const int dir = (int)(intptr_t)lv_event_get_user_data(e);
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) { edRepeat = 0; return; }
  int mult = 1;
  if (code == LV_EVENT_LONG_PRESSED_REPEAT) mult = (++edRepeat > 15) ? 10 : 1;
  edSet(edVal + dir * mult * edF->step, true);
}

static void edLeave() {
  displaySetBrightness(settings.brightness);   // drop the preview if cancelled
  if (edReturn == scrHome) goHome();
  else backToMenu();
}

static void onEdDone(lv_event_t*) {
  *edTarget = edVal;
  if (edF->field) settingsSave();   // profile steps are saved by their own flow
  if (edAfter) edAfter();
  else edLeave();
}

static void onEdGesture(lv_event_t*) {
  if (editDial.tracking) return;   // dragging the dial sideways isn't a swipe
  if (swipedRight()) edLeave();    // cancel
}

static void buildEditor() {
  scrEdit = makeScreen();
  lv_obj_add_event_cb(scrEdit, onEdGesture, LV_EVENT_GESTURE, nullptr);

  edArc = makeDial(scrEdit);
  attachDial(editDial, edArc, [](int v) { edSet(v, false); }, [] { lv_arc_set_value(edArc, edVal); });

  edTitle = makeLabel(scrEdit, FONT_14, "", 0, -62);
  lv_obj_add_style(edTitle, &stDim, 0);
  edValue = makeLabel(scrEdit, fontBig, "", 0, -22);
  edUnit = makeLabel(scrEdit, FONT_14, "", 0, 12);
  lv_obj_add_style(edUnit, &stDim, 0);

  for (int i = 0; i < 2; i++) {
    const int dir = i ? 1 : -1;
    lv_obj_t* b = makeButton(scrEdit, 40, 40, i ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS,
                             FONT_16, false, nullptr);
    lv_obj_align(b, LV_ALIGN_CENTER, S(dir * 40), S(52));
    void* ud = (void*)(intptr_t)dir;
    lv_obj_add_event_cb(b, onEdStep, LV_EVENT_PRESSED, ud);
    lv_obj_add_event_cb(b, onEdStep, LV_EVENT_SHORT_CLICKED, ud);
    lv_obj_add_event_cb(b, onEdStep, LV_EVENT_LONG_PRESSED_REPEAT, ud);
  }

  lv_obj_t* done = makeButton(scrEdit, 40, 40, LV_SYMBOL_OK, FONT_16, true, onEdDone);
  lv_obj_align(done, LV_ALIGN_CENTER, 0, S(92));
  edDoneLbl = lv_obj_get_child(done, 0);
}

// A settings field, or (with target) any value with f's limits. after: runs on done
// instead of going back; next: the done button shows an arrow, as another value follows.
static void openEditor(const NumField* f, lv_obj_t* returnTo, int* target, const char* title,
                       void (*after)(), bool next, int minV) {
  edF = f;
  edTarget = target ? target : &(settings.*(f->field));
  edReturn = returnTo;
  edAfter = after;
  edMin = minV >= 0 ? minV : f->min;
  setText(edDoneLbl, next ? LV_SYMBOL_RIGHT : LV_SYMBOL_OK);
  // Editor to editor isn't a screen change, but a double tap on "next" mustn't also confirm the time
  if (curScr == scrEdit) guardInput(GUARD_SCREEN_MS);
  char buf[24];
  upperCopy(buf, sizeof buf, title ? title : f->title);
  lv_label_set_text(edTitle, buf);
  lv_arc_set_range(edArc, edMin, f->max);
  edSet(*edTarget, true);
  showScreen(scrEdit);
}

// ---------------------------------------------------------------------------
// Choice screen (mode, start switch)
// ---------------------------------------------------------------------------
static void onChoice(lv_event_t* e) {
  const int idx = (int)(intptr_t)lv_event_get_user_data(e);
  if (chKind == IK_MODE) settings.mode = idx;
  else if (chKind == IK_PURGE) settings.purge = idx;
  else settings.extSwitch = idx;
  settingsSave();
  backToMenu();
}

static void onSwipeBackToMenu(lv_event_t*) {
  if (swipedRight()) backToMenu();
}

static void buildChoice() {
  scrChoice = makeScreen();
  lv_obj_add_event_cb(scrChoice, onSwipeBackToMenu, LV_EVENT_GESTURE, nullptr);
  chTitle = makeLabel(scrChoice, FONT_14, "", 0, -74);
  lv_obj_add_style(chTitle, &stDim, 0);
  for (int i = 0; i < 3; i++) {
    chBtn[i] = makeButton(scrChoice, 150, 40, "", FONT_16, false, onChoice, (void*)(intptr_t)i);
    lv_obj_add_style(chBtn[i], &stBtnAccent, LV_STATE_CHECKED);
    lv_obj_align(chBtn[i], LV_ALIGN_CENTER, 0, S(-30 + i * 48));
    chLbl[i] = lv_obj_get_child(chBtn[i], 0);
  }
}

// Mode offers Manual and Timed, plus Profile while profiles are on
static void openChoice(int kind) {
  chKind = kind;
  const bool mode = kind == IK_MODE, purge = kind == IK_PURGE;
  const int current = mode ? settings.mode : purge ? settings.purge : settings.extSwitch;
  const int n = mode ? modeCount() : purge ? PURGE_COUNT : EXT_COUNT;
  lv_label_set_text(chTitle, mode ? "MODE" : purge ? "PURGE" : "START SWITCH");
  for (int i = 0; i < 3; i++) {
    if (i >= n) { lv_obj_add_flag(chBtn[i], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_remove_flag(chBtn[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(chBtn[i], LV_ALIGN_CENTER, 0, S(-30 + i * 48 + (3 - n) * 24));   // centred as a group
    lv_label_set_text(chLbl[i], mode ? modeName(i) : purge ? purgeName(i) : extSwitchName(i));
    if (i == current) lv_obj_add_state(chBtn[i], LV_STATE_CHECKED);
    else lv_obj_remove_state(chBtn[i], LV_STATE_CHECKED);
  }
  showScreen(scrChoice);
}

// ---------------------------------------------------------------------------
// Accent colour picker: hue ring around the edge, saturation arc inside it
// (white on the left, full colour on the right), tap the centre to confirm.
// Angles are screen degrees: 0 = 3 o'clock, increasing clockwise.
// ---------------------------------------------------------------------------
static constexpr int HUE_R = S(105);  // centre line of the hue ring
static constexpr int HUE_W = S(22);   // hue ring thickness
static constexpr int SAT_R = S(78);   // centre line of the saturation arc
static constexpr int SAT_W = S(14);
static constexpr float SAT_A0 = 145;  // white end (bottom left)
static constexpr float SAT_A1 = 35;   // full colour end (bottom right)
enum { PICK_NONE, PICK_HUE, PICK_SAT };

static int pickMode = PICK_NONE;
static int prevHue = 0, prevSat = 0;

static float degNorm(float d) {
  while (d < 0) d += 360;
  while (d >= 360) d -= 360;
  return d;
}

static float hueToDeg(int hue) { return degNorm(hue - 90.0f); }   // red at the top
static float satToDeg(int sat) { return SAT_A0 - (SAT_A0 - SAT_A1) * sat / 100.0f; }

static void polar(float r, float deg, int32_t* x, int32_t* y) {
  const float a = deg * (float)PI / 180.0f;
  *x = (int32_t)lroundf(r * cosf(a));
  *y = (int32_t)lroundf(r * sinf(a));
}

// The rings are drawn as many small overlapping dots: each is a tiny draw
// task, which is far cheaper on the C3 than gradient or arc-segment drawing.
static void drawDot(lv_layer_t* layer, lv_draw_rect_dsc_t* d, int32_t cx, int32_t cy,
                    float r, float deg, int size) {
  int32_t x, y;
  polar(r, deg, &x, &y);
  lv_area_t a = { cx + x - size / 2, cy + y - size / 2, cx + x - size / 2 + size - 1, cy + y - size / 2 + size - 1 };
  const lv_area_t& clip = layer->_clip_area;   // skip dots outside the band being rendered
  if (a.x2 < clip.x1 || a.x1 > clip.x2 || a.y2 < clip.y1 || a.y1 > clip.y2) return;
  lv_draw_rect(layer, d, &a);
}

static void satArea(lv_area_t* a) {   // screen area covered by the saturation arc
  int32_t x, y;
  polar(SAT_R, SAT_A1, &x, &y);
  const int pad = SAT_W / 2 + S(2);
  a->x1 = CX - x - pad;
  a->x2 = CX + x + pad;
  a->y1 = CX + y - pad;
  a->y2 = CX + SAT_R + pad;
}

static void onWheelDraw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_coords(lv_event_get_target_obj(e), &c);
  const int32_t cx = (c.x1 + c.x2 + 1) / 2;
  const int32_t cy = (c.y1 + c.y2 + 1) / 2;

  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.bg_opa = LV_OPA_COVER;

  const int hueDots = 168 * LCD_W / 240;   // spacing stays the same on bigger screens
  for (int i = 0; i < hueDots; i++) {
    const int hue = i * 360 / hueDots;
    d.bg_color = col(hsvToRgb(hue, 100, 100));
    drawDot(layer, &d, cx, cy, HUE_R, hueToDeg(hue), HUE_W);
  }

  const int satDots = 40 * LCD_W / 240;
  for (int i = 0; i <= satDots; i++) {
    const int sat = i * 100 / satDots;
    d.bg_color = col(hsvToRgb(settings.accentHue, sat, 100));
    drawDot(layer, &d, cx, cy, SAT_R, satToDeg(sat), SAT_W);
  }
}

static lv_obj_t *acWheel, *acHueKnob, *acSatKnob, *acHex;

static void placeKnobs() {
  int32_t x, y;
  polar(HUE_R, hueToDeg(settings.accentHue), &x, &y);
  lv_obj_align(acHueKnob, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_color(acHueKnob, col(hsvToRgb(settings.accentHue, 100, 100)), 0);
  polar(SAT_R, satToDeg(settings.accentSat), &x, &y);
  lv_obj_align(acSatKnob, LV_ALIGN_CENTER, x, y);
  lv_obj_set_style_bg_color(acSatKnob, col(accentRgb()), 0);
}

static void refreshAccentPicker() {
  placeKnobs();
  char buf[12];
  snprintf(buf, sizeof buf, "#%06lX", (unsigned long)accentRgb());
  setText(acHex, buf);
}

// Which control (if any) a screen point is on
static int pickAt(const lv_point_t& p, float* deg) {
  const float dx = p.x - (float)CX, dy = p.y - (float)CX;
  const float dist = sqrtf(dx * dx + dy * dy);
  *deg = degNorm(atan2f(dy, dx) * 180.0f / (float)PI);
  if (dist >= S(90) && dist <= S(130)) return PICK_HUE;
  if (dist >= S(60) && dist < S(90) && *deg >= SAT_A1 - 15 && *deg <= SAT_A0 + 15) return PICK_SAT;
  return PICK_NONE;
}

static void onWheelTouch(lv_event_t* e) {
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) {
    pickMode = PICK_NONE;
    return;
  }
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  float deg;
  const int at = pickAt(p, &deg);
  if (code == LV_EVENT_PRESSED) pickMode = at;   // a drag stays on the control it started on

  if (pickMode == PICK_HUE) {
    const int hue = (int)lroundf(degNorm(deg + 90.0f)) % 360;
    if (hue == settings.accentHue) return;
    settings.accentHue = hue;
    lv_area_t a;
    satArea(&a);
    lv_obj_invalidate_area(acWheel, &a);   // the saturation arc follows the hue
  } else if (pickMode == PICK_SAT) {
    float t;
    if (deg >= SAT_A1 && deg <= SAT_A0) t = (SAT_A0 - deg) / (SAT_A0 - SAT_A1);
    else t = (deg > SAT_A0 && deg <= 270) ? 0.0f : 1.0f;   // past either end
    const int sat = (int)lroundf(t * 100);
    if (sat == settings.accentSat) return;
    settings.accentSat = sat;
  } else {
    return;
  }
  applyAccent();
  refreshAccentPicker();
}

static void onAccentDone(lv_event_t*) {
  settingsSave();
  backToMenu();
}

static void revertAccent();

static void onAccentGesture(lv_event_t*) {
  if (pickMode != PICK_NONE || !swipedRight()) return;   // not while dragging a ring
  revertAccent();   // cancel: put the old colour back
  backToMenu();
}

static lv_obj_t* makeKnob(int size) {
  lv_obj_t* k = lv_obj_create(scrAccent);
  lv_obj_remove_style_all(k);
  lv_obj_set_size(k, size, size);
  lv_obj_set_style_radius(k, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(k, col(C_TEXT), 0);
  lv_obj_set_style_border_width(k, S(3), 0);
  lv_obj_set_style_outline_color(k, col(C_BG), 0);
  lv_obj_set_style_outline_width(k, S(2), 0);
  lv_obj_remove_flag(k, LV_OBJ_FLAG_CLICKABLE);
  return k;
}

static void buildAccent() {
  scrAccent = makeScreen();
  lv_obj_add_event_cb(scrAccent, onAccentGesture, LV_EVENT_GESTURE, nullptr);

  acWheel = lv_obj_create(scrAccent);
  lv_obj_remove_style_all(acWheel);
  lv_obj_set_size(acWheel, LCD_W, LCD_H);
  lv_obj_center(acWheel);
  lv_obj_remove_flag(acWheel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(acWheel, onWheelDraw, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(acWheel, onWheelTouch, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(acWheel, onWheelTouch, LV_EVENT_PRESSING, nullptr);
  lv_obj_add_event_cb(acWheel, onWheelTouch, LV_EVENT_RELEASED, nullptr);
  lv_obj_add_event_cb(acWheel, onWheelTouch, LV_EVENT_PRESS_LOST, nullptr);
  lv_obj_add_event_cb(acWheel, onWheelTouch, LV_EVENT_INDEV_RESET, nullptr);

  lv_obj_t* t = makeLabel(scrAccent, FONT_14, "ACCENT", 0, -52);
  lv_obj_add_style(t, &stDim, 0);
  lv_obj_t* done = makeButton(scrAccent, 58, 58, LV_SYMBOL_OK, FONT_20, true, onAccentDone);
  lv_obj_align(done, LV_ALIGN_CENTER, 0, S(-6));
  acHex = makeLabel(scrAccent, FONT_14, "", 0, 36);
  lv_obj_add_style(acHex, &stDim, 0);

  acSatKnob = makeKnob(SAT_W + S(8));
  acHueKnob = makeKnob(HUE_W + S(6));
}

static void revertAccent() {
  settings.accentHue = prevHue;
  settings.accentSat = prevSat;
  pickMode = PICK_NONE;
  applyAccent();
}

static void openAccent() {
  prevHue = settings.accentHue;
  prevSat = settings.accentSat;
  refreshAccentPicker();
  showScreen(scrAccent);
}

// ---------------------------------------------------------------------------
// Confirmation (reset settings, delete a profile)
// ---------------------------------------------------------------------------
static lv_obj_t *cfText, *cfOkLbl;
static void (*cfAction)() = nullptr;

static void resetCounter() {
  counters = {};
  countersSave();
  backToMenu();
}

static void resetSettings() {
  settingsReset();
  applyAccent();
  displaySetBrightness(settings.brightness);
  backToMenu();
}

static void onConfirmOk(lv_event_t*) {
  if (cfAction) cfAction();
}

static void onConfirmCancel(lv_event_t*) { backToMenu(); }

static void buildConfirm() {
  scrConfirm = makeScreen();
  lv_obj_add_event_cb(scrConfirm, onSwipeBackToMenu, LV_EVENT_GESTURE, nullptr);
  cfText = makeLabel(scrConfirm, FONT_16, "", 0, -40);
  lv_obj_set_style_text_align(cfText, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t* cancel = makeButton(scrConfirm, 140, 40, "Cancel", FONT_16, false, onConfirmCancel);
  lv_obj_align(cancel, LV_ALIGN_CENTER, 0, S(14));
  lv_obj_t* ok = makeButton(scrConfirm, 140, 40, "", FONT_16, true, onConfirmOk);
  lv_obj_align(ok, LV_ALIGN_CENTER, 0, S(62));
  cfOkLbl = lv_obj_get_child(ok, 0);
}

static void openConfirm(const char* text, const char* ok, void (*action)()) {
  lv_label_set_text(cfText, text);
  lv_label_set_text(cfOkLbl, ok);
  cfAction = action;
  showScreen(scrConfirm);
}

// ---------------------------------------------------------------------------
// Secret feature: a message for a moment when a grind finishes
// ---------------------------------------------------------------------------
static constexpr uint32_t SPLASH_MS = 1000;

static void buildSplash() {
  scrSplash = makeScreen();
  lv_obj_t* l = makeLabel(scrSplash, FONT_20, "thanks for grinding kitten", 0, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l, S(170));
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
}

// A grind has finished when it runs to its end, or when Manual (which has no
// end) is stopped. Not when a timed or profile run is cut short, after a jam
// clear on its own, or on the BOOT/PWR emergency stop.
static bool grindFinished(StopReason why) {
  if (!motor::lastStopWasGrind()) return false;
  if (why == STOP_DONE) return true;
  return motor::activeMode() == MODE_MANUAL && (why == STOP_USER || why == STOP_AUTO);
}

// ---------------------------------------------------------------------------
// Periodic refresh
// ---------------------------------------------------------------------------
static void uiTick(lv_timer_t*) {
  const bool busy = motor::busy();
  if (busy && !motor::isJamClear() && motor::activeMode() == MODE_MANUAL) lastRunMs = motor::elapsedMs();

  const StopReason why = motor::takeStopReason();
  switch (why) {
    case STOP_DONE: showMessage("DONE"); break;
    case STOP_AUTO: showMessage("AUTO-STOP"); break;
    case STOP_USER:
    case STOP_HARD: showMessage("STOPPED"); break;
    default: break;
  }
  if (why != STOP_NONE && settings.secret && grindFinished(why) && curScr == scrHome) {
    showScreen(scrSplash);
    splashUntil = millis() + SPLASH_MS;
  }
  if (curScr == scrSplash && (int32_t)(millis() - splashUntil) >= 0) goHome();

  // Runtime counter: saved when the motor stops, not while it runs
  static bool wasBusy = false;
  if (wasBusy && !busy) countersSave();
  wasBusy = busy;

  // Whatever started the motor (touch, start switch), show the run. A touch
  // still in progress on another screen is abandoned, so lifting the finger
  // can't act on a row or keep dragging the colour ring.
  if (busy && curScr != scrHome) {
    abandonTouch();
    if (curScr == scrAccent) revertAccent();
    goHome();
  }
  if (curScr == scrHome) homeRefresh();

  // Screen saving: dim when untouched, then off. Never while the motor is busy.
  if (busy) lv_display_trigger_activity(nullptr);
  const uint32_t idle = lv_display_get_inactive_time(nullptr);
  setScreenState(idle >= SCREEN_OFF_AFTER_MS ? SCREEN_OFF : idle >= DIM_AFTER_MS ? SCREEN_DIM : SCREEN_ON);
}

void uiBegin() {
#if defined(BOARD_AMOLED_175)
  fontBig = lv_tiny_ttf_create_data(font_montserrat_ttf, font_montserrat_ttf_len, S(48));
#endif
  initStyles();
  applyAccent();
  buildHome();
  buildSettings();
  buildEditor();
  buildChoice();
  buildAccent();
  buildConfirm();
  buildSplash();

  curScr = scrHome;
  lv_screen_load(scrHome);
  homeRefresh();
  lv_timer_create(uiTick, 50, nullptr);
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
    lv_indev_add_event_cb(i, onIndevPressed, LV_EVENT_PRESSED, nullptr);
}
