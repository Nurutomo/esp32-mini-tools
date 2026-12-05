#pragma once

#include <stdint.h>
#include <string.h>

// Pure C++ system hardware configuration & validation model (host-testable).

enum DisplayDriverType : uint8_t {
  DISP_NONE = 0,         // Headless (Serial & Web UI remote screen only)
  DISP_OLED_SSD1306 = 1, // I2C OLED 128x64
  DISP_LCD_I2C = 2,      // I2C Character LCD 16x2 / 20x4 (PCF8574)
  DISP_TFT_ILI9341 = 3   // SPI TFT 320x240 RGB565
};

struct SystemConfig {
  uint8_t displayType;
  // I2C Display configuration
  int8_t i2cSda;
  int8_t i2cScl;
  uint8_t i2cAddr;
  uint8_t lcdCols;
  uint8_t lcdRows;
  // SPI TFT Display configuration
  int8_t spiMosi;
  int8_t spiMiso;
  int8_t spiSclk;
  int8_t tftCs;
  int8_t tftDc;
  int8_t tftRst;
  int8_t tftBl;
  // Physical GPIO D-Pad navigation pins (-1 = disabled)
  int8_t btnUp;
  int8_t btnDown;
  int8_t btnLeft;
  int8_t btnRight;
  int8_t btnOk;
  int8_t btnBack;
  // Default connectivity states & AP credentials
  bool wifiEnabled;
  bool bleEnabled;
  char apSsid[32];
  char apPass[32];
  char staSsid[32];
  char staPass[32];
};

inline int8_t maxBoardGpio() {
#if defined(CONFIG_IDF_TARGET_ESP32C3)
  return 21;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  return 48;
#else
  return 39;
#endif
}

inline bool isValidGpioPin(int8_t pin) {
  return pin >= 0 && pin <= maxBoardGpio();
}

inline int8_t clampGpioOrDisabled(int8_t pin) {
  if (pin < 0) return -1;
  const int8_t maxPin = maxBoardGpio();
  return pin > maxPin ? maxPin : pin;
}

inline void loadDefaultSystemConfig(SystemConfig& cfg) {
  memset(&cfg, 0, sizeof(cfg));
  cfg.displayType = DISP_OLED_SSD1306;

#ifdef OLED_SDA_PIN
  cfg.i2cSda = OLED_SDA_PIN;
#else
  cfg.i2cSda = 21;
#endif
#ifdef OLED_SCL_PIN
  cfg.i2cScl = OLED_SCL_PIN;
#else
  cfg.i2cScl = 22;
#endif
#ifdef OLED_I2C_ADDRESS
  cfg.i2cAddr = OLED_I2C_ADDRESS;
#else
  cfg.i2cAddr = 0x3C;
#endif
  cfg.lcdCols = 16;
  cfg.lcdRows = 2;

#if defined(CONFIG_IDF_TARGET_ESP32C3)
  cfg.spiMosi = 6;
  cfg.spiMiso = 5;
  cfg.spiSclk = 4;
  cfg.tftCs   = 7;
  cfg.tftDc   = 3;
  cfg.tftRst  = 2;
  cfg.tftBl   = -1;

  // On C3 SuperMini, default to disabled (-1) so analog/LED/I2C pins do not conflict.
  cfg.btnUp    = -1;
  cfg.btnDown  = -1;
  cfg.btnLeft  = -1;
  cfg.btnRight = -1;
  cfg.btnOk    = -1;
  cfg.btnBack  = -1;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  cfg.spiMosi = 11;
  cfg.spiMiso = 13;
  cfg.spiSclk = 12;
  cfg.tftCs   = 10;
  cfg.tftDc   = 14;
  cfg.tftRst  = 15;
  cfg.tftBl   = 16;

  cfg.btnUp    = -1;
  cfg.btnDown  = -1;
  cfg.btnLeft  = -1;
  cfg.btnRight = -1;
  cfg.btnOk    = -1;
  cfg.btnBack  = -1;
#else
  cfg.spiMosi = 23;
  cfg.spiMiso = 19;
  cfg.spiSclk = 18;
  cfg.tftCs   = 5;
  cfg.tftDc   = 2;
  cfg.tftRst  = 4;
  cfg.tftBl   = 15;

  cfg.btnUp    = 32;
  cfg.btnDown  = 33;
  cfg.btnLeft  = 25;
  cfg.btnRight = 26;
  cfg.btnOk    = 27;
  cfg.btnBack  = 14;
#endif

#if defined(USE_WIFI)
  cfg.wifiEnabled = true;
#else
  cfg.wifiEnabled = false;
#endif
  cfg.bleEnabled = true;
  strncpy(cfg.apSsid, "FlipperESP32-OS", sizeof(cfg.apSsid) - 1);
  strncpy(cfg.apPass, "12345678", sizeof(cfg.apPass) - 1);
}

inline void sanitizeSystemConfig(SystemConfig& cfg) {
  if (cfg.displayType > DISP_TFT_ILI9341) cfg.displayType = DISP_OLED_SSD1306;
  cfg.i2cSda = clampGpioOrDisabled(cfg.i2cSda);
  cfg.i2cScl = clampGpioOrDisabled(cfg.i2cScl);
  if (cfg.lcdCols < 8) cfg.lcdCols = 8;
  if (cfg.lcdCols > 20) cfg.lcdCols = 20;
  if (cfg.lcdRows < 1) cfg.lcdRows = 1;
  if (cfg.lcdRows > 4) cfg.lcdRows = 4;

  cfg.spiMosi = clampGpioOrDisabled(cfg.spiMosi);
  cfg.spiMiso = clampGpioOrDisabled(cfg.spiMiso);
  cfg.spiSclk = clampGpioOrDisabled(cfg.spiSclk);
  cfg.tftCs   = clampGpioOrDisabled(cfg.tftCs);
  cfg.tftDc   = clampGpioOrDisabled(cfg.tftDc);
  cfg.tftRst  = clampGpioOrDisabled(cfg.tftRst);
  cfg.tftBl   = clampGpioOrDisabled(cfg.tftBl);

  cfg.btnUp    = clampGpioOrDisabled(cfg.btnUp);
  cfg.btnDown  = clampGpioOrDisabled(cfg.btnDown);
  cfg.btnLeft  = clampGpioOrDisabled(cfg.btnLeft);
  cfg.btnRight = clampGpioOrDisabled(cfg.btnRight);
  cfg.btnOk    = clampGpioOrDisabled(cfg.btnOk);
  cfg.btnBack  = clampGpioOrDisabled(cfg.btnBack);

  cfg.apSsid[sizeof(cfg.apSsid) - 1] = '\0';
  cfg.apPass[sizeof(cfg.apPass) - 1] = '\0';
  cfg.staSsid[sizeof(cfg.staSsid) - 1] = '\0';
  cfg.staPass[sizeof(cfg.staPass) - 1] = '\0';
  if (cfg.apSsid[0] == '\0') {
    strncpy(cfg.apSsid, "FlipperESP32-OS", sizeof(cfg.apSsid) - 1);
  }
}
