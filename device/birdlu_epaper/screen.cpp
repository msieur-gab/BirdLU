// See screen.h. Partial refresh (0.3 s) for each change, a full refresh (2 s, flashes) every tenth to clear ghosting.
// Pins from Waveshare's user_config.h: DC 10, CS 11, SCK 12, MOSI 13, RST 9, BUSY 8, power 6 (low = on).
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include "qrcode.h"
#include "screen.h"
#include "bird_image.h"
#include "src/display/epaper_driver_bsp.h"

static epaper_driver_display* epd = nullptr;
static GFXcanvas1 canvas(200, 200);       // 1 = black
static int partials = 0;

static void push() {
  for (int y = 0; y < 200; y++)
    for (int x = 0; x < 200; x++)
      epd->EPD_DrawColorPixel(x, y, canvas.getPixel(x, y) ? DRIVER_COLOR_BLACK : DRIVER_COLOR_WHITE);
  if (++partials >= 10) {                 // full refresh now and then
    partials = 0;
    epd->EPD_Init();
    epd->EPD_DisplayPartBaseImage();
    epd->EPD_Init_Partial();
  } else {
    epd->EPD_DisplayPart();
  }
}

static void centred(const char* s, int y, const GFXfont* f) {
  int16_t x1, y1;
  uint16_t w, h;
  canvas.setFont(f);
  canvas.getTextBounds(s, 0, y, &x1, &y1, &w, &h);
  canvas.setCursor((200 - (int)w) / 2 - x1, y);
  canvas.print(s);
}

void screenBegin() {
  pinMode(6, OUTPUT);
  digitalWrite(6, LOW);
  custom_lcd_spi_t c = {};
  c.cs = 11; c.dc = 10; c.rst = 9; c.busy = 8; c.mosi = 13; c.scl = 12;
  c.spi_host = SPI2_HOST;
  c.buffer_len = 5000;
  epd = new epaper_driver_display(200, 200, c);
  epd->EPD_Init();
  epd->EPD_Clear();
  epd->EPD_DisplayPartBaseImage();
  epd->EPD_Init_Partial();
  canvas.setTextColor(1);
  canvas.setTextWrap(false);
}

void screenBird(int volumeBars, int batteryBars) {
  canvas.fillScreen(1);                                   // black
  canvas.drawBitmap(0, 0, BIRD_IMAGE, 200, 200, 0);       // the image's white pixels
  if (volumeBars >= 0) {                                  // three rising bars in the top-left corner, white on black
    for (int b = 0; b < 3; b++) {
      int x = 6 + b * 9, h = 8 + b * 6, y = 30 - h;
      if (b < volumeBars) canvas.fillRect(x, y, 6, h, 0);
      else canvas.drawRect(x, y, 6, h, 0);
    }
    if (volumeBars == 0) canvas.drawLine(4, 6, 32, 32, 0);   // silent: crossed out
  }
  if (batteryBars >= 0) {                                 // a small battery in the top-right corner, white on black
    canvas.drawRect(164, 8, 27, 13, 0);
    canvas.fillRect(191, 11, 3, 7, 0);
    for (int b = 0; b < batteryBars && b < 4; b++) canvas.fillRect(166 + b * 6, 10, 5, 9, 0);
  }
  push();
}

static const char* qrCaption = nullptr;
static void drawQr(esp_qrcode_handle_t q) {
  int n = esp_qrcode_get_size(q), scale = 166 / (n + 2);     // a quiet zone of one module each side
  if (scale < 1) scale = 1;
  int side = n * scale, ox = (200 - side) / 2, oy = 8 + scale;
  canvas.fillScreen(0);
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (esp_qrcode_get_module(q, x, y)) canvas.fillRect(ox + x * scale, oy + y * scale, scale, scale, 1);
  centred(qrCaption, 194, &FreeSans9pt7b);
  push();
}

void screenQr(const char* qrText, const char* caption) {
  qrCaption = caption;
  esp_qrcode_config_t cfg = {};
  cfg.display_func = drawQr;
  cfg.max_qrcode_version = 10;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_MED;
  esp_qrcode_generate(&cfg, qrText);
}
