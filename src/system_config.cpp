#include "system_config.h"

ConfigManager sysConfig;

void ConfigManager::loadDefaults() {
  loadDefaultSystemConfig(cfg);
}

void ConfigManager::begin() {
  loadDefaults();
  if (!prefs.begin("flipper_os", false)) {
    return;
  }
  if (!prefs.getBool("initialized", false)) {
    save();
    prefs.putBool("initialized", true);
  } else {
    cfg.displayType = prefs.getUChar("dispType", cfg.displayType);
    cfg.i2cSda      = prefs.getChar("i2cSda", cfg.i2cSda);
    cfg.i2cScl      = prefs.getChar("i2cScl", cfg.i2cScl);
    cfg.i2cAddr     = prefs.getUChar("i2cAddr", cfg.i2cAddr);
    cfg.lcdCols     = prefs.getUChar("lcdCols", cfg.lcdCols);
    cfg.lcdRows     = prefs.getUChar("lcdRows", cfg.lcdRows);

    cfg.spiMosi     = prefs.getChar("spiMosi", cfg.spiMosi);
    cfg.spiMiso     = prefs.getChar("spiMiso", cfg.spiMiso);
    cfg.spiSclk     = prefs.getChar("spiSclk", cfg.spiSclk);
    cfg.tftCs       = prefs.getChar("tftCs", cfg.tftCs);
    cfg.tftDc       = prefs.getChar("tftDc", cfg.tftDc);
    cfg.tftRst      = prefs.getChar("tftRst", cfg.tftRst);
    cfg.tftBl       = prefs.getChar("tftBl", cfg.tftBl);

    cfg.btnUp       = prefs.getChar("btnUp", cfg.btnUp);
    cfg.btnDown     = prefs.getChar("btnDown", cfg.btnDown);
    cfg.btnLeft     = prefs.getChar("btnLeft", cfg.btnLeft);
    cfg.btnRight    = prefs.getChar("btnRight", cfg.btnRight);
    cfg.btnOk       = prefs.getChar("btnOk", cfg.btnOk);
    cfg.btnBack     = prefs.getChar("btnBack", cfg.btnBack);

    cfg.wifiEnabled = prefs.getBool("wifiEn", cfg.wifiEnabled);
    cfg.bleEnabled  = prefs.getBool("bleEn", cfg.bleEnabled);
    prefs.getString("apSsid", cfg.apSsid, sizeof(cfg.apSsid));
    prefs.getString("apPass", cfg.apPass, sizeof(cfg.apPass));
    prefs.getString("staSsid", cfg.staSsid, sizeof(cfg.staSsid));
    prefs.getString("staPass", cfg.staPass, sizeof(cfg.staPass));
    sanitizeSystemConfig(cfg);
  }
  prefs.end();
}

void ConfigManager::save() {
  sanitizeSystemConfig(cfg);
  if (!prefs.begin("flipper_os", false)) {
    return;
  }
  prefs.putUChar("dispType", cfg.displayType);
  prefs.putChar("i2cSda", cfg.i2cSda);
  prefs.putChar("i2cScl", cfg.i2cScl);
  prefs.putUChar("i2cAddr", cfg.i2cAddr);
  prefs.putUChar("lcdCols", cfg.lcdCols);
  prefs.putUChar("lcdRows", cfg.lcdRows);

  prefs.putChar("spiMosi", cfg.spiMosi);
  prefs.putChar("spiMiso", cfg.spiMiso);
  prefs.putChar("spiSclk", cfg.spiSclk);
  prefs.putChar("tftCs", cfg.tftCs);
  prefs.putChar("tftDc", cfg.tftDc);
  prefs.putChar("tftRst", cfg.tftRst);
  prefs.putChar("tftBl", cfg.tftBl);

  prefs.putChar("btnUp", cfg.btnUp);
  prefs.putChar("btnDown", cfg.btnDown);
  prefs.putChar("btnLeft", cfg.btnLeft);
  prefs.putChar("btnRight", cfg.btnRight);
  prefs.putChar("btnOk", cfg.btnOk);
  prefs.putChar("btnBack", cfg.btnBack);

  prefs.putBool("wifiEn", cfg.wifiEnabled);
  prefs.putBool("bleEn", cfg.bleEnabled);
  prefs.putString("apSsid", cfg.apSsid);
  prefs.putString("apPass", cfg.apPass);
  prefs.putString("staSsid", cfg.staSsid);
  prefs.putString("staPass", cfg.staPass);
  prefs.putBool("initialized", true);
  prefs.end();
}

void ConfigManager::resetDefaults() {
  loadDefaults();
  save();
}
