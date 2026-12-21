/**
 * LVGL 9.2 configuration shared by the grinder controller (ESP32-C3, 240x240, no PSRAM)
 * and the coffee scale (ESP32-S3, 466x466 AMOLED, 8 MB PSRAM). Both sketches use the
 * same file because Arduino only allows one lv_conf.h; it adapts to the board.
 *
 * Arduino IDE / arduino-cli: copy this file into your Arduino "libraries" folder so it
 * sits NEXT TO the lvgl folder, e.g.
 *     ~/Documents/Arduino/libraries/lv_conf.h
 *     ~/Documents/Arduino/libraries/lvgl/
 *
 * Anything not set here falls back to LVGL's defaults (see lv_conf_internal.h).
 */
#if 1 /* Set to 1 to enable content */

#ifndef LV_CONF_H
#define LV_CONF_H

/* Revision of this file. Each sketch refuses to build with an older copy. */
#define PROJECT_LV_CONF_REV     3

/* Colour */
#define LV_COLOR_DEPTH 16

/* Memory.
 * Boards with PSRAM (the scale): LVGL uses the normal heap, which spills into PSRAM.
 * Boards without (the grinder): LVGL's own 128 KB pool. The grinder UI peaks at about
 * 62 KB; its ui.cpp refuses to build with less. */
#if defined(BOARD_HAS_PSRAM)
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_CLIB
#else
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_BUILTIN
#define LV_MEM_SIZE             (128 * 1024U)
#endif
#define LV_USE_STDLIB_STRING    LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF   LV_STDLIB_BUILTIN

/* Rendering */
#define LV_DEF_REFR_PERIOD      20      /* ms, ~50 fps max */
#define LV_DPI_DEF              200     /* small, dense screens */
#define LV_USE_OS               LV_OS_NONE
#define LV_USE_DRAW_SW          1
#define LV_DRAW_SW_COMPLEX      1       /* needed for arcs and rounded corners */

/* Logging and asserts */
#define LV_USE_LOG              0
#define LV_USE_ASSERT_NULL      1
#define LV_USE_ASSERT_MALLOC    1

/* Fonts. Unused sizes cost nothing: the linker drops fonts a sketch doesn't use.
 * 14-28 suit 240 px screens, 28-48 suit the 466 px scale. */
#define LV_FONT_MONTSERRAT_14   1
#define LV_FONT_MONTSERRAT_16   1
#define LV_FONT_MONTSERRAT_20   1
#define LV_FONT_MONTSERRAT_28   1
#define LV_FONT_MONTSERRAT_32   1
#define LV_FONT_MONTSERRAT_40   1
#define LV_FONT_MONTSERRAT_48   1
#define LV_FONT_DEFAULT         &lv_font_montserrat_16

/* Runtime TrueType rendering, for text bigger than 48 px (the scale's weight readout) */
#define LV_USE_TINY_TTF          1
#define LV_TINY_TTF_FILE_SUPPORT 0

/* Theme */
#define LV_USE_THEME_DEFAULT    1
#define LV_THEME_DEFAULT_DARK   1
#define LV_THEME_DEFAULT_GROW   0
#define LV_THEME_DEFAULT_TRANSITION_TIME 60
#define LV_USE_THEME_SIMPLE     0
#define LV_USE_THEME_MONO       0

/* Widgets: only what the UI uses */
#define LV_USE_ANIMIMG          0
#define LV_USE_ARC              1
#define LV_USE_BAR              0
#define LV_USE_BUTTON           1
#define LV_USE_BUTTONMATRIX     0
#define LV_USE_CALENDAR         0
#define LV_USE_CANVAS           0
#define LV_USE_CHART            0
#define LV_USE_CHECKBOX         0
#define LV_USE_DROPDOWN         0
#define LV_USE_IMAGE            1
#define LV_USE_IMAGEBUTTON      0
#define LV_USE_KEYBOARD         0
#define LV_USE_LABEL            1
#define LV_USE_LED              0
#define LV_USE_LINE             0
#define LV_USE_LIST             0
#define LV_USE_LOTTIE           0
#define LV_USE_MENU             0
#define LV_USE_MSGBOX           0
#define LV_USE_ROLLER           0
#define LV_USE_SCALE            0
#define LV_USE_SLIDER           0
#define LV_USE_SPAN             0
#define LV_USE_SPINBOX          0
#define LV_USE_SPINNER          0
#define LV_USE_SWITCH           0
#define LV_USE_TEXTAREA         0
#define LV_USE_TABLE            0
#define LV_USE_TABVIEW          0
#define LV_USE_TILEVIEW         0
#define LV_USE_WIN              0

/* Layouts */
#define LV_USE_FLEX             1
#define LV_USE_GRID             0

/* Extras we don't need */
#define LV_USE_SNAPSHOT         0
#define LV_USE_SYSMON           0
#define LV_USE_PROFILER         0
#define LV_USE_MONKEY           0
#define LV_USE_GRIDNAV          0
#define LV_USE_FRAGMENT         0
#define LV_USE_IMGFONT          0
#define LV_USE_OBSERVER         0
#define LV_USE_IME_PINYIN       0
#define LV_USE_FILE_EXPLORER    0
#define LV_BUILD_EXAMPLES       0
#define LV_USE_DEMO_WIDGETS     0

#endif /* LV_CONF_H */
#endif /* Enable content */
