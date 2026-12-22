// Display, touch and LVGL glue for the Waveshare ESP32-S3-Touch-AMOLED-1.75 (ESP32-S3).
// Based on the coffee scale's driver, which is confirmed on hardware.
#include "config.h"
#if defined(BOARD_AMOLED_175)
#include "display.h"
#include <Arduino.h>
#include <Wire.h>
#include <LovyanGFX.hpp>
#include <lgfx/v1/panel/Panel_CO5300.hpp>
#include <TouchDrvCSTXXX.hpp>
#include <esp_heap_caps.h>
#include <lvgl.h>

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_CO5300 _panel;
  lgfx::Bus_SPI _bus;

 public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = LCD_QSPI_HZ;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = true;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = PIN_LCD_SCLK;
      cfg.pin_io0 = PIN_LCD_SIO0;      // quad SPI
      cfg.pin_io1 = PIN_LCD_SIO1;
      cfg.pin_io2 = PIN_LCD_SIO2;
      cfg.pin_io3 = PIN_LCD_SIO3;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = PIN_LCD_CS;
      cfg.pin_rst = PIN_LCD_RST;
      cfg.pin_busy = -1;
      cfg.panel_width = LCD_W;
      cfg.panel_height = LCD_H;
      cfg.memory_width = LCD_W + LCD_COL_OFFSET;
      cfg.memory_height = LCD_H;
      cfg.offset_x = LCD_COL_OFFSET;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.readable = false;
      cfg.invert = false;
      cfg.rgb_order = false;
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};

static LGFX tft;
static TouchDrvCST92xx touch;
static bool touchOk = false;

static void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  const int32_t w = lv_area_get_width(area);
  const int32_t h = lv_area_get_height(area);
  tft.startWrite();
  tft.setAddrWindow(area->x1, area->y1, w, h);
  tft.writePixels(reinterpret_cast<lgfx::rgb565_t*>(px), w * h);
  tft.endWrite();
  lv_display_flush_ready(disp);
}

// The CO5300 only accepts windows that start on an even pixel and have an even size
static void roundAreaCb(lv_event_t* e) {
  lv_area_t* a = static_cast<lv_area_t*>(lv_event_get_param(e));
  a->x1 &= ~1;
  a->y1 &= ~1;
  a->x2 |= 1;
  a->y2 |= 1;
}

static void touchCb(lv_indev_t*, lv_indev_data_t* data) {
  int16_t x, y;
  if (touchOk && touch.getPoint(&x, &y, 1) > 0) {
    data->state = LV_INDEV_STATE_PRESSED;
    data->point.x = x;
    data->point.y = y;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

static uint32_t tickCb() { return millis(); }

void displaySetBrightness(int pct) {
  pct = constrain(pct, 0, 100);
  tft.setBrightness((uint8_t)(pct * 255 / 100));   // AMOLED brightness is a panel command
}

void displaySleep(bool sleep) {
  if (sleep) {
    tft.setBrightness(0);
    tft.sleep();
  } else {
    tft.wakeup();                 // the caller sets the brightness again
  }
}

// TCA9554 input register: bit IOEXP_PWR_KEY (SYS_OUT) is high while PWR is held.
// Read at most every 30 ms: the I2C bus is shared with the touch controller.
bool displayPwrKey() {
  static uint32_t lastMs = 0;
  static bool held = false;
  const uint32_t now = millis();
  if (now - lastMs >= 30) {
    lastMs = now;
    Wire.beginTransmission(I2C_ADDR_IOEXP);
    Wire.write(0x00);
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(I2C_ADDR_IOEXP, 1) == 1) {
      held = (Wire.read() >> IOEXP_PWR_KEY) & 1;
    }
  }
  return held;
}

void displayBegin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);   // shared by touch, power chip and I/O expander

  tft.init();
  tft.setRotation(LCD_ROTATION);
  tft.setBrightness(0);              // stay dark until the first frame is drawn
  tft.fillScreen(TFT_BLACK);

  touch.setPins(PIN_TOUCH_RST, PIN_TOUCH_INT);
  touchOk = touch.begin(Wire, I2C_ADDR_TOUCH, PIN_I2C_SDA, PIN_I2C_SCL);
  if (touchOk) {
    touch.setMaxCoordinates(LCD_W, LCD_H);
    touch.setMirrorXY(TOUCH_MIRROR_X, TOUCH_MIRROR_Y);
  }

  lv_init();
  lv_tick_set_cb(tickCb);

  lv_display_t* disp = lv_display_create(LCD_W, LCD_H);
  lv_display_set_flush_cb(disp, flushCb);
  lv_display_add_event_cb(disp, roundAreaCb, LV_EVENT_INVALIDATE_AREA, nullptr);
  const size_t bufBytes = LCD_W * LVGL_BUF_LINES * 2;
  void* buf1 = heap_caps_malloc(bufBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  void* buf2 = heap_caps_malloc(bufBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  lv_display_set_buffers(disp, buf1, buf2, bufBytes, LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
}

#endif  // BOARD_AMOLED_175
