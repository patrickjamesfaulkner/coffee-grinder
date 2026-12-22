// Display, touch and LVGL glue. One implementation per board:
//   display_2424.cpp   ESP32-2424S012C (LCD with a PWM backlight)
//   display_amoled.cpp Waveshare ESP32-S3-Touch-AMOLED-1.75
#pragma once

void displayBegin();                 // panel + touch + LVGL
void displaySetBrightness(int pct);  // 0-100
void displaySleep(bool sleep);       // panel off/on; touch stays awake so it can wake it
bool displayPwrKey();                // the board's PWR button is held (false if there isn't one)
