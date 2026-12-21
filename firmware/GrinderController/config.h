// Grinder controller - hardware configuration
// Board: ESP32-2424S012C (ESP32-C3-MINI-1U, 1.28" GC9A01 240x240 round IPS, CST816D touch)
// ESC:   Bristol Bot Builders Featherweight Brushed ESC v2 ("FeatherESC"), RC PWM input
#pragma once

// ---------------------------------------------------------------------------
// On-board display and touch (fixed by the board, don't change)
// ---------------------------------------------------------------------------
#define PIN_LCD_SCLK   6
#define PIN_LCD_MOSI   7
#define PIN_LCD_CS     10
#define PIN_LCD_DC     2
#define PIN_LCD_BL     3      // backlight MOSFET gate
#define PIN_TOUCH_SDA  4
#define PIN_TOUCH_SCL  5
#define PIN_TOUCH_INT  0
#define PIN_TOUCH_RST  1
#define PIN_BOOT_BTN   9      // on-board BOOT button, used as a hardware STOP button

// ---------------------------------------------------------------------------
// External connections, on the 4-pin 1.0 mm (JST-SH) UART connector:
//   3V3 | GND | TX (GPIO21) | RX (GPIO20)
// ---------------------------------------------------------------------------
#define PIN_ESC_SIGNAL 20     // "RX" pin  -> ESC signal wire (white/yellow)
#define PIN_EXT_SWITCH 21     // "TX" pin  -> optional start switch to GND (e.g. portafilter microswitch)

// ---------------------------------------------------------------------------
// Display tuning. If the picture is wrong, change these.
// ---------------------------------------------------------------------------
#define LCD_SPI_HZ          80000000  // drop to 40000000 if you see speckles or glitches
#define LCD_INVERT          true      // IPS panels normally need colour inversion
#define LCD_RGB_ORDER       false     // flip if red and blue are swapped
#define LCD_ROTATION        3         // 0-3 = 0/90/180/270 deg clockwise (3 = 90 deg anticlockwise), 4-7 also mirror
#define TOUCH_ROTATION      0         // adjust if touches land in the wrong place
#define LVGL_BUF_LINES      40        // partial render buffer height (RAM vs speed)

// ---------------------------------------------------------------------------
// ESC signal (standard RC servo PWM)
// ---------------------------------------------------------------------------
#define ESC_PWM_HZ          50        // 50 Hz = 20 ms frame, works with any RC ESC
#define ESC_PWM_BITS        14        // ~1.2 us resolution at 50 Hz
#define ESC_LEDC_CHANNEL    0         // LEDC timer 0
#define BL_LEDC_CHANNEL     2         // LEDC timer 1 (must not share a timer with the ESC)
#define BL_PWM_HZ           5000
#define ESC_ARM_MS          3000      // send neutral this long at power-up so the ESC arms
#define JAM_PAUSE_MS        250       // neutral pause between direction changes
#define JAM_LEADIN_MS       500       // neutral pause before jam clearing starts from a grind
#define JAM_HOLD_MAX_MS     30000     // holding the jam button clears for at most this long
#define FAST_RAMP_MS        80        // ramp used for pulses and jam clearing

// Loop watchdog: if the firmware hangs, the chip resets, the ESC signal stops
// and the ESC's own failsafe stops the motor.
#define WATCHDOG_MS         3000

#define FIRMWARE_VERSION    "1.2.2"
