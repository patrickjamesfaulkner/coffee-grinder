// Grinder controller - hardware configuration
//
// Two display boards are supported. The board is picked from the chip you compile for:
//   ESP32-C3 -> ESP32-2424S012C   (1.28" GC9A01 240x240 round IPS, CST816D touch)
//   ESP32-S3 -> Waveshare ESP32-S3-Touch-AMOLED-1.75 (1.75" CO5300 466x466 AMOLED,
//               CST9217 touch, AXP2101 power management, TCA9554 I/O expander)
// ESC: Bristol Bot Builders Featherweight Brushed ESC v2 ("FeatherESC"), RC PWM input
#pragma once

#if defined(__has_include)
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>   // defines CONFIG_IDF_TARGET_* (also in plain .c files)
#endif
#endif

#if !defined(BOARD_2424S012) && !defined(BOARD_AMOLED_175)
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define BOARD_AMOLED_175 1
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#define BOARD_2424S012 1
#else
#error "Unknown board: compile for an ESP32-C3 (ESP32-2424S012C) or ESP32-S3 (Waveshare AMOLED 1.75)"
#endif
#endif

#if defined(BOARD_2424S012)
// ===========================================================================
// ESP32-2424S012C
// ===========================================================================
#define BOARD_NAME     "ESP32-2424S012C"
#define LCD_W          240
#define LCD_H          240

// On-board display and touch (fixed by the board, don't change)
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

// External connections, on the 4-pin 1.0 mm (JST-SH) UART connector:
//   3V3 | GND | TX (GPIO21) | RX (GPIO20)
#define PIN_ESC_SIGNAL 20     // "RX" pin  -> ESC signal wire (white/yellow)
#define PIN_EXT_SWITCH 21     // "TX" pin  -> optional start switch to GND (e.g. portafilter microswitch)

// Display tuning. If the picture is wrong, change these.
#define LCD_SPI_HZ          80000000  // drop to 40000000 if you see speckles or glitches
#define LCD_INVERT          true      // IPS panels normally need colour inversion
#define LCD_RGB_ORDER       false     // flip if red and blue are swapped
#define LCD_ROTATION        3         // 0-3 = 0/90/180/270 deg clockwise (3 = 90 deg anticlockwise), 4-7 also mirror
#define TOUCH_ROTATION      0         // adjust if touches land in the wrong place
#define LVGL_BUF_LINES      40        // partial render buffer height (RAM vs speed)
#define BL_LEDC_CHANNEL     2         // LEDC timer 1 (must not share a timer with the ESC)
#define BL_PWM_HZ           5000

#elif defined(BOARD_AMOLED_175)
// ===========================================================================
// Waveshare ESP32-S3-Touch-AMOLED-1.75 (pins from Waveshare's schematic, as used
// and confirmed on hardware by the coffee scale firmware)
// ===========================================================================
#define BOARD_NAME     "Waveshare AMOLED 1.75"
#define LCD_W          466
#define LCD_H          466

// On-board parts (fixed by the board, don't change)
#define PIN_LCD_CS       12
#define PIN_LCD_SCLK     38
#define PIN_LCD_SIO0     4
#define PIN_LCD_SIO1     5
#define PIN_LCD_SIO2     6
#define PIN_LCD_SIO3     7
#define PIN_LCD_RST      39
#define LCD_COL_OFFSET   6         // the panel's first visible column
#define PIN_I2C_SDA      15        // shared: touch, power chip, I/O expander, RTC, IMU, audio codec
#define PIN_I2C_SCL      14
#define PIN_TOUCH_INT    11
#define PIN_TOUCH_RST    40
#define I2C_ADDR_TOUCH   0x5A      // CST9217
#define I2C_ADDR_IOEXP   0x20      // TCA9554 (A0-A2 tied low)
#define IOEXP_PWR_KEY    4         // expander input 4 = SYS_OUT: high while PWR is held
#define PIN_BOOT_BTN     0         // on-board BOOT button, used as a hardware STOP button

// External connections, on the 8-pin 2.54 mm header H2:
//   1 VBUS (5 V)   2 GND   3 VCC3V3   4 U0TXD/GPIO43   5 U0RXD/GPIO44
//   6 GPIO16       7 GPIO17   8 GPIO18
// The ESC's servo lead powers the board through pin 1 (BEC 5 V via a Schottky diode)
// and pin 2, so no USB-C pigtail is needed. GPIO43 is avoided: it prints boot messages.
#define PIN_ESC_SIGNAL   16        // header pin 6 -> ESC signal wire (quiet at boot, not a strapping pin)
#define PIN_EXT_SWITCH   17        // header pin 7 -> optional start switch to GND

// Display tuning
#define LCD_QSPI_HZ      40000000  // can try 80000000 for faster full-screen redraws
#define LCD_ROTATION     0         // 0-3 = 0/90/180/270 deg clockwise
#define TOUCH_MIRROR_X   true      // the touch layer is mounted 180 degrees to the panel
#define TOUCH_MIRROR_Y   true
#define LVGL_BUF_LINES   40        // two partial render buffers in internal RAM (must be even)
#endif

// ---------------------------------------------------------------------------
// Screen saving. AMOLED panels can burn in if a static screen is left on for
// hours, so the screen dims when untouched and then switches off. It never
// dims while the motor is running; a touch, the start switch or a button wakes
// it, and the touch that wakes a switched-off screen doesn't press anything.
// ---------------------------------------------------------------------------
#define DIM_AFTER_MS        60000     // dim after this long untouched
#define DIM_BRIGHTNESS      10        // percent
#define SCREEN_OFF_AFTER_MS 600000    // then switch the screen off (10 minutes)

// ---------------------------------------------------------------------------
// ESC signal (standard RC servo PWM)
// ---------------------------------------------------------------------------
#define ESC_PWM_HZ          50        // 50 Hz = 20 ms frame, works with any RC ESC
#define ESC_PWM_BITS        14        // ~1.2 us resolution at 50 Hz
#define ESC_LEDC_CHANNEL    0         // LEDC timer 0
#define ESC_ARM_MS          3000      // send neutral this long at power-up so the ESC arms
#define JAM_PAUSE_MS        250       // neutral pause between direction changes
#define JAM_LEADIN_MS       500       // neutral pause before jam clearing starts from a grind
#define JAM_HOLD_MAX_MS     30000     // holding the jam button clears for at most this long
#define FAST_RAMP_MS        80        // ramp used for jam clearing
#define SOFT_STOP_MS        250       // a grind ramps out over this long when paused, stopped or done (0 = cut)

// Loop watchdog: if the firmware hangs, the chip resets, the ESC signal stops
// and the ESC's own failsafe stops the motor.
#define WATCHDOG_MS         3000

#define FIRMWARE_VERSION    "1.4.1"
