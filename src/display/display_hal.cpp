#include "display_hal.h"
#include "font5x7.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ARDUINO
#include <Wire.h>
#include <SPI.h>
#endif

DisplayHAL displayHal;

namespace {

int clampInt(int v, int lo, int hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

void swapInt(int& a, int& b) {
  const int tmp = a;
  a = b;
  b = tmp;
}

}  // namespace

// ============================================================================
// RasterDisplayBase (shared 128x64 rasterizer for pixel displays)
// ============================================================================

void RasterDisplayBase::drawLine(int x0, int y0, int x1, int y1, bool color) {
  const bool steep = abs(y1 - y0) > abs(x1 - x0);
  if (steep) {
    swapInt(x0, y0);
    swapInt(x1, y1);
  }
  if (x0 > x1) {
    swapInt(x0, x1);
    swapInt(y0, y1);
  }
  const int dx = x1 - x0;
  const int dy = abs(y1 - y0);
  int err = dx / 2;
  const int ystep = (y0 < y1) ? 1 : -1;
  for (; x0 <= x1; ++x0) {
    if (steep) drawPixel(y0, x0, color);
    else drawPixel(x0, y0, color);
    err -= dy;
    if (err < 0) {
      y0 += ystep;
      err += dx;
    }
  }
}

void RasterDisplayBase::drawRect(int x, int y, int w, int h, bool fill, bool color) {
  if (w <= 0 || h <= 0) return;
  if (fill) {
    for (int j = y; j < y + h; ++j) {
      for (int i = x; i < x + w; ++i) {
        drawPixel(i, j, color);
      }
    }
  } else {
    drawLine(x, y, x + w - 1, y, color);
    drawLine(x, y + h - 1, x + w - 1, y + h - 1, color);
    drawLine(x, y, x, y + h - 1, color);
    drawLine(x + w - 1, y, x + w - 1, y + h - 1, color);
  }
}

void RasterDisplayBase::drawRoundRect(int x, int y, int w, int h, int r, bool fill, bool color) {
  if (w <= 0 || h <= 0) return;
  if (r <= 0) {
    drawRect(x, y, w, h, fill, color);
    return;
  }
  const int maxR = (w < h ? w : h) / 2;
  if (r > maxR) r = maxR;

  if (fill) {
    drawRect(x + r, y, w - 2 * r, h, true, color);
    drawRect(x, y + r, r, h - 2 * r, true, color);
    drawRect(x + w - r, y + r, r, h - 2 * r, true, color);
  } else {
    drawLine(x + r, y, x + w - r - 1, y, color);
    drawLine(x + r, y + h - 1, x + w - r - 1, y + h - 1, color);
    drawLine(x, y + r, x, y + h - r - 1, color);
    drawLine(x + w - 1, y + r, x + w - 1, y + h - r - 1, color);
  }

  int f = 1 - r;
  int ddFx = 1;
  int ddFy = -2 * r;
  int cx = 0;
  int cy = r;
  const int cxLeft = x + r;
  const int cxRight = x + w - r - 1;
  const int cyTop = y + r;
  const int cyBot = y + h - r - 1;

  while (cx < cy) {
    if (f >= 0) {
      --cy;
      ddFy += 2;
      f += ddFy;
    }
    ++cx;
    ddFx += 2;
    f += ddFx;
    if (fill) {
      drawLine(cxLeft - cx, cyTop - cy, cxRight + cx, cyTop - cy, color);
      drawLine(cxLeft - cx, cyBot + cy, cxRight + cx, cyBot + cy, color);
      drawLine(cxLeft - cy, cyTop - cx, cxRight + cy, cyTop - cx, color);
      drawLine(cxLeft - cy, cyBot + cx, cxRight + cy, cyBot + cx, color);
    } else {
      drawPixel(cxRight + cx, cyBot + cy, color);
      drawPixel(cxLeft - cx, cyBot + cy, color);
      drawPixel(cxRight + cy, cyBot + cx, color);
      drawPixel(cxLeft - cy, cyBot + cx, color);
      drawPixel(cxRight + cx, cyTop - cy, color);
      drawPixel(cxLeft - cx, cyTop - cy, color);
      drawPixel(cxRight + cy, cyTop - cx, color);
      drawPixel(cxLeft - cy, cyTop - cx, color);
    }
  }
}

void RasterDisplayBase::fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool color) {
  if (y0 > y1) { swapInt(y0, y1); swapInt(x0, x1); }
  if (y1 > y2) { swapInt(y1, y2); swapInt(x1, x2); }
  if (y0 > y1) { swapInt(y0, y1); swapInt(x0, x1); }

  if (y0 == y2) {
    int a = x0, b = x0;
    if (x1 < a) a = x1; else if (x1 > b) b = x1;
    if (x2 < a) a = x2; else if (x2 > b) b = x2;
    drawLine(a, y0, b, y0, color);
    return;
  }

  const int dx01 = x1 - x0, dy01 = y1 - y0;
  const int dx02 = x2 - x0, dy02 = y2 - y0;
  const int dx12 = x2 - x1, dy12 = y2 - y1;
  int32_t sa = 0, sb = 0;
  const int last = (y1 == y2) ? y1 : y1 - 1;

  for (int y = y0; y <= last; ++y) {
    int a = x0 + (dy01 != 0 ? sa / dy01 : 0);
    int b = x0 + (dy02 != 0 ? sb / dy02 : 0);
    sa += dx01;
    sb += dx02;
    if (a > b) swapInt(a, b);
    drawLine(a, y, b, y, color);
  }

  sa = static_cast<int32_t>(dx12) * (last + 1 - y1);
  sb = static_cast<int32_t>(dx02) * (last + 1 - y0);
  for (int y = last + 1; y <= y2; ++y) {
    int a = x1 + (dy12 != 0 ? sa / dy12 : 0);
    int b = x0 + (dy02 != 0 ? sb / dy02 : 0);
    sa += dx12;
    sb += dx02;
    if (a > b) swapInt(a, b);
    drawLine(a, y, b, y, color);
  }
}

void RasterDisplayBase::drawBitmap(int x, int y, const uint8_t* bitmap, int w, int h, bool color) {
  if (bitmap == nullptr || w <= 0 || h <= 0) return;
  const int byteWidth = (w + 7) / 8;
  uint8_t b = 0;
  for (int j = 0; j < h; ++j) {
    for (int i = 0; i < w; ++i) {
      if ((i & 7) == 0) b = bitmap[j * byteWidth + i / 8];
      else b <<= 1;
      if (b & 0x80) drawPixel(x + i, y + j, color);
    }
  }
}

void RasterDisplayBase::drawChar(int x, int y, char c, bool fg, bool bg, int scale, bool opaqueBg) {
  if (scale < 1) scale = 1;
  unsigned char uc = static_cast<unsigned char>(c);
  if (uc < 32 || uc > 127) uc = '?';
  const uint8_t* glyph = FONT5X7[uc - 32];

  for (int col = 0; col < 5; ++col) {
    const uint8_t line = glyph[col];
    for (int row = 0; row < 7; ++row) {
      const bool on = ((line >> row) & 0x01) != 0;
      if (on || opaqueBg) {
        const bool pixColor = on ? fg : bg;
        if (scale == 1) drawPixel(x + col, y + row, pixColor);
        else drawRect(x + col * scale, y + row * scale, scale, scale, true, pixColor);
      }
    }
  }
  if (opaqueBg) {
    if (scale == 1) drawLine(x + 5, y, x + 5, y + 6, bg);
    else drawRect(x + 5 * scale, y, scale, 7 * scale, true, bg);
  }
}

void RasterDisplayBase::drawText(int x, int y, const char* text, bool invert, int scale) {
  if (text == nullptr) return;
  if (scale < 1) scale = 1;
  const size_t len = strlen(text);
  if (invert) {
    drawRect(x - 1, y - 1, static_cast<int>(len) * 6 * scale + 2, 7 * scale + 2, true, true);
  }
  int cx = x;
  for (size_t i = 0; i < len; ++i) {
    if (cx > width() - 5 * scale) break;
    drawChar(cx, y, text[i], !invert, invert, scale, invert);
    cx += 6 * scale;
  }
}

void RasterDisplayBase::drawProgressBar(int x, int y, int w, int h, int percent) {
  percent = clampInt(percent, 0, 100);
  drawRect(x, y, w, h, false, true);
  const int fillW = ((w - 4) * percent) / 100;
  if (fillW > 0 && h > 4) {
    drawRect(x + 2, y + 2, fillW, h - 4, true, true);
  }
}

#ifdef ARDUINO
// ============================================================================
// Driver 1: Native I2C OLED SSD1306 (128x64) with Dirty-Page Flush
// ============================================================================

bool SSD1306Display::sendCmd(uint8_t cmd) {
  Wire.beginTransmission(addr_);
  Wire.write(0x00);
  Wire.write(cmd);
  return Wire.endTransmission() == 0;
}

bool SSD1306Display::sendPage(uint8_t page, uint8_t colStart, uint8_t colEnd, const uint8_t* row) {
  const uint8_t setup[] = {0x00, 0x22, page, page, 0x21, colStart, colEnd};
  Wire.beginTransmission(addr_);
  const size_t setupWritten = Wire.write(setup, sizeof(setup));
  if (setupWritten != sizeof(setup) || Wire.endTransmission() != 0) return false;

  constexpr uint8_t kI2cChunk = 31;
  const uint8_t count = static_cast<uint8_t>(colEnd - colStart + 1);
  for (uint8_t sent = 0; sent < count;) {
    const uint8_t n = (count - sent) < kI2cChunk ? (count - sent) : kI2cChunk;
    Wire.beginTransmission(addr_);
    const size_t ctlWritten = Wire.write(0x40);
    const size_t dataWritten = Wire.write(row + colStart + sent, n);
    if (ctlWritten != 1 || dataWritten != n || Wire.endTransmission() != 0) return false;
    sent += n;
  }
  return true;
}

bool SSD1306Display::initAtAddress(uint8_t candidate) {
  Wire.beginTransmission(candidate);
  if (Wire.endTransmission() != 0) return false;

  addr_ = candidate;
  static constexpr uint8_t kInitSeq[] = {
    0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
    0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
    0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
  };
  for (uint8_t c : kInitSeq) {
    if (!sendCmd(c)) return false;
  }
  return true;
}

bool SSD1306Display::init(const SystemConfig& cfg) {
  ready_ = false;
  sentValid_ = false;
  if (!isValidGpioPin(cfg.i2cSda) || !isValidGpioPin(cfg.i2cScl)) return false;

  Wire.end();
  if (!Wire.begin(cfg.i2cSda, cfg.i2cScl)) return false;
  Wire.setClock(100000);

  bool found = false;
  if (cfg.i2cAddr != 0 && initAtAddress(cfg.i2cAddr)) found = true;
  if (!found && cfg.i2cAddr != 0x3C && initAtAddress(0x3C)) found = true;
  if (!found && cfg.i2cAddr != 0x3D && initAtAddress(0x3D)) found = true;
  if (!found) {
    for (uint8_t a = 0x08; a <= 0x77; ++a) {
      if (a == cfg.i2cAddr || a == 0x3C || a == 0x3D) continue;
      if (initAtAddress(a)) {
        found = true;
        break;
      }
    }
  }

  if (!found) return false;
  Wire.setClock(400000);
  ready_ = true;
  clear();
  flush();
  return true;
}

void SSD1306Display::clear() {
  memset(buffer_, 0, sizeof(buffer_));
}

void SSD1306Display::drawPixel(int x, int y, bool color) {
  if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
  if (color) buffer_[x + (y / 8) * 128] |= static_cast<uint8_t>(1U << (y & 7));
  else       buffer_[x + (y / 8) * 128] &= static_cast<uint8_t>(~(1U << (y & 7)));
}

void SSD1306Display::setInverted(bool invert) {
  if (!ready_) return;
  sendCmd(invert ? 0xA7 : 0xA6);
}

void SSD1306Display::flush() {
  if (!ready_) return;
  for (uint8_t page = 0; page < 8; ++page) {
    const uint8_t* row = buffer_ + page * 128;
    uint8_t* sentRow = sentFrame_ + page * 128;
    if (sentValid_ && memcmp(row, sentRow, 128) == 0) continue;

    uint8_t first = 0;
    uint8_t last = 127;
    if (sentValid_) {
      while (first < 128 && row[first] == sentRow[first]) ++first;
      while (last > first && row[last] == sentRow[last]) --last;
    }
    if (!sendPage(page, first, last, row)) {
      sentValid_ = false;
      return;
    }
    memcpy(sentRow, row, 128);
  }
  sentValid_ = true;
}

bool SSD1306Display::probe() {
  if (!ready_) return false;
  Wire.beginTransmission(addr_);
  if (Wire.endTransmission() != 0) {
    ready_ = false;
    sentValid_ = false;
    Wire.setClock(100000);
    return false;
  }
  return true;
}

// ============================================================================
// Driver 2: Native I2C Character LCD (PCF8574 16x2 / 20x4)
// ============================================================================

void I2CLcdDisplay::expanderWrite(uint8_t data) {
  Wire.beginTransmission(addr_);
  Wire.write(data | 0x08);  // Backlight ON (P3)
  Wire.endTransmission();
}

void I2CLcdDisplay::pulseEnable(uint8_t data) {
  expanderWrite(data | 0x04);
  delayMicroseconds(1);
  expanderWrite(data & ~0x04);
  delayMicroseconds(50);
}

void I2CLcdDisplay::write4Bits(uint8_t value) {
  expanderWrite(value);
  pulseEnable(value);
}

void I2CLcdDisplay::sendByte(uint8_t value, uint8_t mode) {
  write4Bits((value & 0xF0) | mode);
  write4Bits(((value << 4) & 0xF0) | mode);
}

bool I2CLcdDisplay::init(const SystemConfig& cfg) {
  ready_ = false;
  if (!isValidGpioPin(cfg.i2cSda) || !isValidGpioPin(cfg.i2cScl)) return false;

  addr_ = cfg.i2cAddr != 0 ? cfg.i2cAddr : 0x27;
  cols_ = static_cast<uint8_t>(clampInt(cfg.lcdCols, 8, 20));
  rows_ = static_cast<uint8_t>(clampInt(cfg.lcdRows, 1, 4));

  Wire.end();
  if (!Wire.begin(cfg.i2cSda, cfg.i2cScl)) return false;
  Wire.setClock(100000);

  Wire.beginTransmission(addr_);
  if (Wire.endTransmission() != 0) return false;

  delay(50);
  expanderWrite(0x00);
  delay(10);
  write4Bits(0x30); delayMicroseconds(4500);
  write4Bits(0x30); delayMicroseconds(4500);
  write4Bits(0x30); delayMicroseconds(150);
  write4Bits(0x20);

  sendByte(0x28, 0);  // 4-bit, 2-line, 5x8
  sendByte(0x0C, 0);  // Display ON, Cursor OFF
  sendByte(0x06, 0);  // Entry mode
  sendByte(0x01, 0);  // Clear
  delay(2);
  ready_ = true;
  clear();
  flush();
  return true;
}

void I2CLcdDisplay::clear() {
  for (int i = 0; i < 4; ++i) lineBuf_[i][0] = '\0';
}

void I2CLcdDisplay::drawText(int x, int y, const char* text, bool invert, int scale) {
  (void)x;
  (void)scale;
  if (text == nullptr) return;
  const int row = clampInt((y * rows_) / 64, 0, rows_ - 1);
  if (invert) snprintf(lineBuf_[row], cols_ + 1, ">%s", text);
  else        snprintf(lineBuf_[row], cols_ + 1, "%s", text);
}

void I2CLcdDisplay::drawProgressBar(int x, int y, int w, int h, int percent) {
  (void)x;
  (void)w;
  (void)h;
  const int row = clampInt((y * rows_) / 64, 0, rows_ - 1);
  const int p = clampInt(percent, 0, 100);
  const int inner = cols_ > 2 ? cols_ - 2 : 0;
  const int bars = (inner * p) / 100;
  int pos = 0;
  lineBuf_[row][pos++] = '[';
  for (int i = 0; i < inner && pos < 20; ++i) {
    lineBuf_[row][pos++] = (i < bars) ? '#' : '-';
  }
  if (pos < 20) lineBuf_[row][pos++] = ']';
  lineBuf_[row][pos] = '\0';
}

void I2CLcdDisplay::flush() {
  if (!ready_) return;
  static constexpr uint8_t kRowOffsets[4] = {0x00, 0x40, 0x14, 0x54};
  for (uint8_t r = 0; r < rows_; ++r) {
    sendByte(0x80 | kRowOffsets[r], 0);
    const size_t len = strlen(lineBuf_[r]);
    for (uint8_t c = 0; c < cols_; ++c) {
      sendByte(static_cast<uint8_t>(c < len ? lineBuf_[r][c] : ' '), 1);
    }
  }
}

bool I2CLcdDisplay::probe() {
  if (!ready_) return false;
  Wire.beginTransmission(addr_);
  if (Wire.endTransmission() != 0) {
    ready_ = false;
    return false;
  }
  return true;
}

// ============================================================================
// Driver 3: Native SPI TFT ILI9341 (320x240 RGB565 Landscape)
// ============================================================================

void ILI9341Display::writeCmd(uint8_t cmd) {
  digitalWrite(pinDc_, LOW);
  digitalWrite(pinCs_, LOW);
  SPI.transfer(cmd);
  digitalWrite(pinCs_, HIGH);
}

void ILI9341Display::writeData(uint8_t data) {
  digitalWrite(pinDc_, HIGH);
  digitalWrite(pinCs_, LOW);
  SPI.transfer(data);
  digitalWrite(pinCs_, HIGH);
}

void ILI9341Display::setAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
  writeCmd(0x2A);
  writeData(x0 >> 8); writeData(x0 & 0xFF);
  writeData(x1 >> 8); writeData(x1 & 0xFF);
  writeCmd(0x2B);
  writeData(y0 >> 8); writeData(y0 & 0xFF);
  writeData(y1 >> 8); writeData(y1 & 0xFF);
  writeCmd(0x2C);
}

void ILI9341Display::fillRectRaw(int x, int y, int w, int h, uint16_t color) {
  if (!ready_ || w <= 0 || h <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > 320) w = 320 - x;
  if (y + h > 240) h = 240 - y;
  if (w <= 0 || h <= 0) return;

  setAddrWindow(static_cast<uint16_t>(x), static_cast<uint16_t>(y),
                static_cast<uint16_t>(x + w - 1), static_cast<uint16_t>(y + h - 1));
  digitalWrite(pinDc_, HIGH);
  digitalWrite(pinCs_, LOW);
  const uint8_t hi = color >> 8;
  const uint8_t lo = color & 0xFF;
  const uint32_t total = static_cast<uint32_t>(w) * static_cast<uint32_t>(h);
  for (uint32_t i = 0; i < total; ++i) {
    SPI.transfer(hi);
    SPI.transfer(lo);
  }
  digitalWrite(pinCs_, HIGH);
}

bool ILI9341Display::init(const SystemConfig& cfg) {
  ready_ = false;
  pinCs_  = cfg.tftCs;
  pinDc_  = cfg.tftDc;
  pinRst_ = cfg.tftRst;
  pinBl_  = cfg.tftBl;

  if (!isValidGpioPin(pinCs_) || !isValidGpioPin(pinDc_) ||
      !isValidGpioPin(cfg.spiSclk) || !isValidGpioPin(cfg.spiMosi)) {
    return false;
  }

  pinMode(pinCs_, OUTPUT);
  pinMode(pinDc_, OUTPUT);
  digitalWrite(pinCs_, HIGH);

  if (isValidGpioPin(pinBl_)) {
    pinMode(pinBl_, OUTPUT);
    digitalWrite(pinBl_, HIGH);
  }
  if (isValidGpioPin(pinRst_)) {
    pinMode(pinRst_, OUTPUT);
    digitalWrite(pinRst_, LOW);
    delay(20);
    digitalWrite(pinRst_, HIGH);
    delay(120);
  }

  SPI.end();
  SPI.begin(cfg.spiSclk, cfg.spiMiso, cfg.spiMosi, pinCs_);
  SPI.setFrequency(27000000);

  writeCmd(0x01);  // Software Reset
  delay(120);
  writeCmd(0x11);  // Sleep Out
  delay(120);
  writeCmd(0x3A); writeData(0x55);  // 16-bit RGB565
  writeCmd(0x36); writeData(0x28);  // Landscape 320x240 BGR
  writeCmd(0x29);  // Display ON

  ready_ = true;
  inverted_ = false;
  clear();
  return true;
}

void ILI9341Display::clear() {
  fillRectRaw(0, 0, 320, 240, inverted_ ? kColorFg : kColorBg);
}

void ILI9341Display::drawPixel(int x, int y, bool color) {
  if (!ready_ || x < 0 || x >= 128 || y < 0 || y >= 64) return;
  const int sx = (x * 320) / 128;
  const int sy = (y * 240) / 64;
  const int sxNext = ((x + 1) * 320) / 128;
  const int syNext = ((y + 1) * 240) / 64;
  const uint16_t c = (color != inverted_) ? kColorFg : kColorBg;
  fillRectRaw(sx, sy, sxNext - sx, syNext - sy, c);
}

void ILI9341Display::drawRect(int x, int y, int w, int h, bool fill, bool color) {
  if (!ready_ || w <= 0 || h <= 0) return;
  const int sx = (x * 320) / 128;
  const int sy = (y * 240) / 64;
  const int sw = (w * 320) / 128;
  const int sh = (h * 240) / 64;
  const uint16_t c = (color != inverted_) ? kColorFg : kColorBg;
  if (fill) {
    fillRectRaw(sx, sy, sw, sh, c);
  } else {
    fillRectRaw(sx, sy, sw, 2, c);
    fillRectRaw(sx, sy + sh - 2, sw, 2, c);
    fillRectRaw(sx, sy, 2, sh, c);
    fillRectRaw(sx + sw - 2, sy, 2, sh, c);
  }
}

void ILI9341Display::setInverted(bool invert) {
  if (!ready_) return;
  inverted_ = invert;
  writeCmd(invert ? 0x21 : 0x20);
}
#endif

// ============================================================================
// DisplayHAL Manager (Hot-Swap Driver + Virtual Screen Mirror)
// ============================================================================

void DisplayHAL::recordMirrorLine(int x, int y, const char* text, bool invert) {
  if (text == nullptr || text[0] == '\0') return;
  const int row = clampInt(y / 8, 0, 7);
  char formatted[48];
  snprintf(formatted, sizeof(formatted), invert ? ">%s" : " %s", text);

  if (x <= 4 || screenMirror_[row][0] == '\0') {
    snprintf(screenMirror_[row], sizeof(screenMirror_[row]), "%s", formatted);
  } else {
    const size_t curLen = strlen(screenMirror_[row]);
    if (curLen + 2 < sizeof(screenMirror_[row])) {
      snprintf(screenMirror_[row] + curLen, sizeof(screenMirror_[row]) - curLen, " %s", text);
    }
  }
}

void DisplayHAL::applyConfig(const SystemConfig& cfg) {
  activeType_ = cfg.displayType;
#ifdef ARDUINO
  switch (cfg.displayType) {
    case DISP_OLED_SSD1306:
      hwConnected = oledDisp_.init(cfg);
      activeDriver_ = hwConnected ? static_cast<IDisplayDriver*>(&oledDisp_)
                                  : static_cast<IDisplayDriver*>(&nullDisp_);
      break;
    case DISP_LCD_I2C:
      hwConnected = lcdDisp_.init(cfg);
      activeDriver_ = hwConnected ? static_cast<IDisplayDriver*>(&lcdDisp_)
                                  : static_cast<IDisplayDriver*>(&nullDisp_);
      break;
    case DISP_TFT_ILI9341:
      hwConnected = tftDisp_.init(cfg);
      activeDriver_ = hwConnected ? static_cast<IDisplayDriver*>(&tftDisp_)
                                  : static_cast<IDisplayDriver*>(&nullDisp_);
      break;
    default:
      hwConnected = false;
      activeDriver_ = &nullDisp_;
      break;
  }
  if (Serial.availableForWrite() > 0) {
    Serial.printf("[HAL-DISP] Active Driver: %s (HW Ready: %s)\n",
                  activeDriver_->driverName(), hwConnected ? "YES" : "NO");
  }
#else
  hwConnected = false;
  activeDriver_ = &nullDisp_;
#endif
}

bool DisplayHAL::probeHotplug(const SystemConfig& cfg) {
#ifdef ARDUINO
  if (cfg.displayType == DISP_NONE) {
    hwConnected = false;
    activeDriver_ = &nullDisp_;
    return false;
  }
  if (cfg.displayType == DISP_OLED_SSD1306) {
    if (hwConnected && oledDisp_.probe()) return true;
    hwConnected = oledDisp_.init(cfg);
    activeDriver_ = hwConnected ? static_cast<IDisplayDriver*>(&oledDisp_)
                                : static_cast<IDisplayDriver*>(&nullDisp_);
    return hwConnected;
  }
  if (cfg.displayType == DISP_LCD_I2C) {
    if (hwConnected && lcdDisp_.probe()) return true;
    hwConnected = lcdDisp_.init(cfg);
    activeDriver_ = hwConnected ? static_cast<IDisplayDriver*>(&lcdDisp_)
                                : static_cast<IDisplayDriver*>(&nullDisp_);
    return hwConnected;
  }
  return hwConnected;
#else
  (void)cfg;
  return false;
#endif
}

void DisplayHAL::clear() {
  for (int i = 0; i < 8; ++i) screenMirror_[i][0] = '\0';
  activeDriver_->clear();
}

void DisplayHAL::drawPixel(int x, int y, bool color) {
  activeDriver_->drawPixel(x, y, color);
}

void DisplayHAL::drawLine(int x0, int y0, int x1, int y1, bool color) {
  activeDriver_->drawLine(x0, y0, x1, y1, color);
}

void DisplayHAL::drawRect(int x, int y, int w, int h, bool fill, bool color) {
  activeDriver_->drawRect(x, y, w, h, fill, color);
}

void DisplayHAL::drawRoundRect(int x, int y, int w, int h, int r, bool fill, bool color) {
  activeDriver_->drawRoundRect(x, y, w, h, r, fill, color);
}

void DisplayHAL::fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool color) {
  activeDriver_->fillTriangle(x0, y0, x1, y1, x2, y2, color);
}

void DisplayHAL::drawBitmap(int x, int y, const uint8_t* bitmap, int w, int h, bool color) {
  activeDriver_->drawBitmap(x, y, bitmap, w, h, color);
}

void DisplayHAL::drawChar(int x, int y, char c, bool fg, bool bg, int scale, bool opaqueBg) {
  activeDriver_->drawChar(x, y, c, fg, bg, scale, opaqueBg);
}

void DisplayHAL::drawText(int x, int y, const char* text, bool invert, int scale) {
  recordMirrorLine(x, y, text, invert);
  activeDriver_->drawText(x, y, text, invert, scale);
}

void DisplayHAL::drawProgressBar(int x, int y, int w, int h, int percent) {
  const int row = clampInt(y / 8, 0, 7);
  snprintf(screenMirror_[row], sizeof(screenMirror_[row]), " [BAR %d%%]", clampInt(percent, 0, 100));
  activeDriver_->drawProgressBar(x, y, w, h, percent);
}

void DisplayHAL::setInverted(bool invert) {
  activeDriver_->setInverted(invert);
}

void DisplayHAL::flush() {
  activeDriver_->flush();
}

void DisplayHAL::getMirrorText(char* out, size_t outSize) const {
  if (out == nullptr || outSize == 0) return;
  out[0] = '\0';
  size_t pos = 0;
  for (int i = 0; i < 8; ++i) {
    if (screenMirror_[i][0] == '\0') continue;
    const int n = snprintf(out + pos, outSize - pos, "%s\n", screenMirror_[i]);
    if (n <= 0 || pos + static_cast<size_t>(n) >= outSize) break;
    pos += static_cast<size_t>(n);
  }
}

#ifdef ARDUINO
String DisplayHAL::getMirrorString() const {
  char buf[384];
  getMirrorText(buf, sizeof(buf));
  return String(buf);
}
#endif
