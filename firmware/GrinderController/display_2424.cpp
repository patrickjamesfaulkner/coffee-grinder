// Display, touch and LVGL glue for the ESP32-2424S012C (ESP32-C3)
#include "config.h"
#if defined(BOARD_2424S012)
#include "display.h"
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <lvgl.h>

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_GC9A01 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Touch_CST816S _touch;   // also handles the CST816D fitted to this board

 public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = LCD_SPI_HZ;
      cfg.freq_read = 20000000;
      cfg.spi_3wire = true;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = PIN_LCD_SCLK;
      cfg.pin_mosi = PIN_LCD_MOSI;
      cfg.pin_miso = -1;
      cfg.pin_dc = PIN_LCD_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = PIN_LCD_CS;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.panel_width = LCD_W;
      cfg.panel_height = LCD_H;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.readable = false;
      cfg.invert = LCD_INVERT;
      cfg.rgb_order = LCD_RGB_ORDER;
      cfg.dlen_16bit = false;
      cfg.bus_shared = false;
      _panel.config(cfg);
    }
    {
      auto cfg = _touch.config();
      cfg.x_min = 0;
      cfg.x_max = LCD_W - 1;
      cfg.y_min = 0;
      cfg.y_max = LCD_H - 1;
      cfg.pin_int = PIN_TOUCH_INT;
      cfg.pin_rst = PIN_TOUCH_RST;
      cfg.bus_shared = false;
      cfg.offset_rotation = TOUCH_ROTATION;
      cfg.i2c_port = 0;
      cfg.i2c_addr = 0x15;
      cfg.pin_sda = PIN_TOUCH_SDA;
      cfg.pin_scl = PIN_TOUCH_SCL;
      cfg.freq = 400000;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
    }
    setPanel(&_panel);
  }
};

static LGFX tft;

// LVGL partial render buffer (RGB565). uint32_t keeps it 4-byte aligned.
static uint32_t drawBuf[LCD_W * LVGL_BUF_LINES / 2];

static void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  const int32_t w = lv_area_get_width(area);
  const int32_t h = lv_area_get_height(area);
  tft.startWrite();
  tft.setAddrWindow(area->x1, area->y1, w, h);
  tft.writePixels(reinterpret_cast<lgfx::rgb565_t*>(px), w * h);
  tft.endWrite();
  lv_display_flush_ready(disp);
}

static void touchCb(lv_indev_t*, lv_indev_data_t* data) {
  uint16_t x, y;
  if (tft.getTouch(&x, &y)) {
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
  ledcWrite(PIN_LCD_BL, (uint32_t)pct * 255 / 100);
}

void displaySleep(bool sleep) {
  if (sleep) {
    displaySetBrightness(0);
    tft.sleep();
  } else {
    tft.wakeup();                 // the caller sets the brightness again
  }
}

bool displayPwrKey() { return false; }   // this board has no PWR button

void displayBegin() {
  ledcAttachChannel(PIN_LCD_BL, BL_PWM_HZ, 8, BL_LEDC_CHANNEL);
  displaySetBrightness(0);   // stay dark until the first frame is drawn

  tft.init();
  tft.setRotation(LCD_ROTATION);
  tft.fillScreen(TFT_BLACK);

  lv_init();
  lv_tick_set_cb(tickCb);

  lv_display_t* disp = lv_display_create(LCD_W, LCD_H);
  lv_display_set_flush_cb(disp, flushCb);
  lv_display_set_buffers(disp, drawBuf, nullptr, sizeof(drawBuf), LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchCb);
}

#endif  // BOARD_2424S012
