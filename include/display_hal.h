#pragma once

#include <stdint.h>
#include <stddef.h>
#include "system_config_model.h"

#ifdef ARDUINO
#include <Arduino.h>
#endif

// Abstract Display Hardware Abstraction Layer (128x64 virtual coordinate space).
class IDisplayDriver {
public:
  virtual ~IDisplayDriver() {}
  virtual bool init(const SystemConfig& cfg) = 0;
  virtual void clear() = 0;
  virtual void drawPixel(int x, int y, bool color) = 0;
  virtual void drawLine(int x0, int y0, int x1, int y1, bool color = true) = 0;
  virtual void drawRect(int x, int y, int w, int h, bool fill = false, bool color = true) = 0;
  virtual void drawRoundRect(int x, int y, int w, int h, int r, bool fill = false, bool color = true) = 0;
  virtual void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool color = true) = 0;
  virtual void drawBitmap(int x, int y, const uint8_t* bitmap, int w, int h, bool color = true) = 0;
  virtual void drawChar(int x, int y, char c, bool fg = true, bool bg = false, int scale = 1, bool opaqueBg = false) = 0;
  virtual void drawText(int x, int y, const char* text, bool invert = false, int scale = 1) = 0;
  virtual void drawProgressBar(int x, int y, int w, int h, int percent) = 0;
  virtual void setInverted(bool invert) = 0;
  virtual void flush() = 0;
  virtual bool isReady() const = 0;
  virtual uint8_t i2cAddress() const { return 0; }
  virtual const char* driverName() const = 0;
  virtual int width() const { return 128; }
  virtual int height() const { return 64; }
};

// Shared rasterizing base for pixel-oriented drivers (SSD1306, ILI9341).
class RasterDisplayBase : public IDisplayDriver {
public:
  void drawLine(int x0, int y0, int x1, int y1, bool color = true) override;
  void drawRect(int x, int y, int w, int h, bool fill = false, bool color = true) override;
  void drawRoundRect(int x, int y, int w, int h, int r, bool fill = false, bool color = true) override;
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool color = true) override;
  void drawBitmap(int x, int y, const uint8_t* bitmap, int w, int h, bool color = true) override;
  void drawChar(int x, int y, char c, bool fg = true, bool bg = false, int scale = 1, bool opaqueBg = false) override;
  void drawText(int x, int y, const char* text, bool invert = false, int scale = 1) override;
  void drawProgressBar(int x, int y, int w, int h, int percent) override;
};

// Headless / Virtual Framebuffer driver (always available, host-testable).
class NullDisplay : public IDisplayDriver {
public:
  bool init(const SystemConfig& cfg) override { (void)cfg; return true; }
  void clear() override {}
  void drawPixel(int, int, bool) override {}
  void drawLine(int, int, int, int, bool) override {}
  void drawRect(int, int, int, int, bool, bool) override {}
  void drawRoundRect(int, int, int, int, int, bool, bool) override {}
  void fillTriangle(int, int, int, int, int, int, bool) override {}
  void drawBitmap(int, int, const uint8_t*, int, int, bool) override {}
  void drawChar(int, int, char, bool, bool, int, bool) override {}
  void drawText(int, int, const char*, bool, int) override {}
  void drawProgressBar(int, int, int, int, int) override {}
  void setInverted(bool) override {}
  void flush() override {}
  bool isReady() const override { return true; }
  const char* driverName() const override { return "HEADLESS"; }
};

#ifdef ARDUINO
class SSD1306Display : public RasterDisplayBase {
private:
  uint8_t addr_ = 0x3C;
  uint8_t buffer_[128 * 64 / 8]{};
  uint8_t sentFrame_[128 * 64 / 8]{};
  bool sentValid_ = false;
  bool ready_ = false;

  bool sendCmd(uint8_t cmd);
  bool sendPage(uint8_t page, uint8_t colStart, uint8_t colEnd, const uint8_t* row);
  bool initAtAddress(uint8_t addr);

public:
  bool init(const SystemConfig& cfg) override;
  void clear() override;
  void drawPixel(int x, int y, bool color) override;
  void setInverted(bool invert) override;
  void flush() override;
  bool probe();
  bool isReady() const override { return ready_; }
  uint8_t i2cAddress() const override { return addr_; }
  const char* driverName() const override { return "OLED_SSD1306"; }
};

class I2CLcdDisplay : public IDisplayDriver {
private:
  uint8_t addr_ = 0x27;
  uint8_t cols_ = 16;
  uint8_t rows_ = 2;
  bool ready_ = false;
  char lineBuf_[4][21]{};

  void expanderWrite(uint8_t data);
  void pulseEnable(uint8_t data);
  void write4Bits(uint8_t value);
  void sendByte(uint8_t value, uint8_t mode);

public:
  bool init(const SystemConfig& cfg) override;
  void clear() override;
  void drawPixel(int, int, bool) override {}
  void drawLine(int, int, int, int, bool) override {}
  void drawRect(int, int, int, int, bool, bool) override {}
  void drawRoundRect(int, int, int, int, int, bool, bool) override {}
  void fillTriangle(int, int, int, int, int, int, bool) override {}
  void drawBitmap(int, int, const uint8_t*, int, int, bool) override {}
  void drawChar(int, int, char, bool, bool, int, bool) override {}
  void drawText(int x, int y, const char* text, bool invert = false, int scale = 1) override;
  void drawProgressBar(int x, int y, int w, int h, int percent) override;
  void setInverted(bool) override {}
  void flush() override;
  bool probe();
  bool isReady() const override { return ready_; }
  uint8_t i2cAddress() const override { return addr_; }
  const char* driverName() const override { return "LCD_I2C"; }
};

class ILI9341Display : public RasterDisplayBase {
private:
  int8_t pinCs_ = -1;
  int8_t pinDc_ = -1;
  int8_t pinRst_ = -1;
  int8_t pinBl_ = -1;
  bool ready_ = false;
  bool inverted_ = false;
  // Flipper Zero inspired orange (#FF8200 -> RGB565 0xFC00) on black
  static constexpr uint16_t kColorBg = 0x0000;
  static constexpr uint16_t kColorFg = 0xFC00;

  void writeCmd(uint8_t cmd);
  void writeData(uint8_t data);
  void setAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
  void fillRectRaw(int x, int y, int w, int h, uint16_t color);

public:
  bool init(const SystemConfig& cfg) override;
  void clear() override;
  void drawPixel(int x, int y, bool color) override;
  void drawRect(int x, int y, int w, int h, bool fill = false, bool color = true) override;
  void setInverted(bool invert) override;
  void flush() override {}
  bool isReady() const override { return ready_; }
  const char* driverName() const override { return "TFT_ILI9341"; }
};
#endif

// Manages hot-swapping display drivers and keeping an 8-line virtual mirror.
class DisplayHAL {
private:
  NullDisplay nullDisp_;
#ifdef ARDUINO
  SSD1306Display oledDisp_;
  I2CLcdDisplay lcdDisp_;
  ILI9341Display tftDisp_;
#endif
  IDisplayDriver* activeDriver_ = &nullDisp_;
  uint8_t activeType_ = DISP_NONE;
  char screenMirror_[8][48]{};

  void recordMirrorLine(int x, int y, const char* text, bool invert);

public:
  bool hwConnected = false;

  void applyConfig(const SystemConfig& cfg);
  bool probeHotplug(const SystemConfig& cfg);

  void clear();
  void drawPixel(int x, int y, bool color = true);
  void drawLine(int x0, int y0, int x1, int y1, bool color = true);
  void drawRect(int x, int y, int w, int h, bool fill = false, bool color = true);
  void drawRoundRect(int x, int y, int w, int h, int r, bool fill = false, bool color = true);
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool color = true);
  void drawBitmap(int x, int y, const uint8_t* bitmap, int w, int h, bool color = true);
  void drawChar(int x, int y, char c, bool fg = true, bool bg = false, int scale = 1, bool opaqueBg = false);
  void drawText(int x, int y, const char* text, bool invert = false, int scale = 1);
  void drawProgressBar(int x, int y, int w, int h, int percent);
  void setInverted(bool invert);
  void flush();

  bool hasActiveOutput() const { return hwConnected || activeType_ == DISP_NONE; }
  bool isHardwareReady() const { return hwConnected; }
  uint8_t activeType() const { return activeType_; }
  uint8_t i2cAddress() const { return activeDriver_->i2cAddress(); }
  const char* getActiveName() const { return activeDriver_->driverName(); }

  void getMirrorText(char* out, size_t outSize) const;
  const char* mirrorLine(int row) const { return (row >= 0 && row < 8) ? screenMirror_[row] : ""; }

#ifdef ARDUINO
  void drawText(int x, int y, const String& text, bool invert = false, int scale = 1) {
    drawText(x, y, text.c_str(), invert, scale);
  }
  String getMirrorString() const;
#endif
};

extern DisplayHAL displayHal;
