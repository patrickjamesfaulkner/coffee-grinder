// Coffee grinder motor controller
//
// ESP32-2424S012C round touchscreen -> RC PWM -> BBB Featherweight Brushed ESC v2 -> DC motor
//
//please ignore patricks bad code
// Libraries: lvgl 9.2.2, LovyanGFX 1.3.x (copy lv_conf.h next to the lvgl library folder)
// Board:     ESP32C3 Dev Module, USB CDC On Boot: Enabled, Partition: Default 4MB with spiffs
// See README.md for wiring and build steps.

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <lvgl.h>
#include "config.h"
#include "display.h"
#include "motor.h"
#include "settings.h"
#include "ui.h"

struct DebouncedInput {
  uint8_t pin;
  bool state;      // debounced, true = pressed (pulled low)
  bool raw;
  uint32_t changedAt;
};

static DebouncedInput bootBtn = { PIN_BOOT_BTN, false, false, 0 };
static DebouncedInput extSwitch = { PIN_EXT_SWITCH, false, false, 0 };

// Returns +1 on press, -1 on release, 0 otherwise
static int poll(DebouncedInput& in) {
  const bool raw = digitalRead(in.pin) == LOW;
  const uint32_t now = millis();
  if (raw != in.raw) {
    in.raw = raw;
    in.changedAt = now;
  }
  if (raw != in.state && now - in.changedAt >= 25) {
    in.state = raw;
    return raw ? 1 : -1;
  }
  return 0;
}

static void handleInputs() {
  // On-board BOOT button: hardware STOP, always active
  if (poll(bootBtn) == 1) motor::stop(STOP_USER);

  // Optional external switch (e.g. portafilter microswitch) to GND
  const int ext = poll(extSwitch);
  if (settings.extSwitch == EXT_TOGGLE && ext == 1) {
    if (motor::busy()) motor::stop(STOP_USER);
    else motor::start();
  } else if (settings.extSwitch == EXT_HOLD) {
    if (ext == 1) motor::start();
    else if (ext == -1) motor::stop(STOP_USER);
  }
}

void setup() {
  // Put the ESC signal at neutral first, before anything slow happens
  settingsLoad();
  motor::begin();

  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  pinMode(PIN_EXT_SWITCH, INPUT_PULLUP);

  displayBegin();
  uiBegin();
  lv_timer_handler();                         // draw the first frame...
  displaySetBrightness(settings.brightness);  // ...then turn the backlight on

  // Reset the chip if loop() ever stalls. After a reset the ESC sees no
  // signal and its failsafe stops the motor.
  esp_task_wdt_config_t wdt = { .timeout_ms = WATCHDOG_MS, .idle_core_mask = 0, .trigger_panic = true };
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  esp_task_wdt_add(nullptr);
}

void loop() {
  handleInputs();
  motor::update();
  lv_timer_handler();
  esp_task_wdt_reset();
  delay(5);
}
