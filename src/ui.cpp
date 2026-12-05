#include "ui.h"

#include <stdio.h>
#include "app_manager.h"
#include "bluetooth_manager.h"
#include "system_config.h"
#include "ui/about.h"
#include "ui/analog_button.h"
#include "ui/bluetooth_info.h"
#include "ui/display.h"
#include "ui/display_internal.h"
#include "ui/games.h"
#include "ui/menu.h"
#include "ui/navigation.h"
#include "ui/settings.h"
#if defined(USE_WIFI)
#include "wifi_manager.h"
#endif

namespace ui {

void renderScreen(const State& current, uint16_t adc, uint8_t pin, const char* status,
                  const char* message, int speed, uint32_t cycle) {
  switch (current.screen) {
    case Screen::RunningApp:
      // FScriptVM owns the display while an app is running.
      break;
    case Screen::Menu:
      menu::render(current.selectedItem);
      break;
    case Screen::AppsMenu: {
      const size_t n = appMgr.apps.size();
      const char* labels[32]{};
      const uint8_t count = static_cast<uint8_t>(n > 32 ? 32 : n);
      for (uint8_t i = 0; i < count; ++i) labels[i] = appMgr.apps[i].title.c_str();
      char hdr[24];
      snprintf(hdr, sizeof(hdr), "Apps (%u)", count);
      display::listScreen(hdr, labels, count, current.selectedApp,
                          "No .fapp installed", "Import via Web/CLI",
                          "OK:Run LEFT:Del");
      break;
    }
    case Screen::LibsMenu: {
      const size_t n = appMgr.libs.size();
      const char* labels[32]{};
      const uint8_t count = static_cast<uint8_t>(n > 32 ? 32 : n);
      for (uint8_t i = 0; i < count; ++i) labels[i] = appMgr.libs[i].title.c_str();
      char hdr[24];
      snprintf(hdr, sizeof(hdr), "DynLibs (%u)", count);
      display::listScreen(hdr, labels, count, current.selectedLib,
                          "No .flib installed", nullptr,
                          "LEFT:Delete BACK:Menu");
      break;
    }
    case Screen::Connectivity: {
      char line0[24];
      char line1[24];
      char ipBuf[24] = "N/A";
#if defined(USE_WIFI)
      wifiGetIpAddress(ipBuf, sizeof(ipBuf));
      snprintf(line0, sizeof(line0), "WiFi: %s", isWifiActive() ? "ON" : "OFF");
#else
      snprintf(line0, sizeof(line0), "WiFi: Disabled");
#endif
      snprintf(line1, sizeof(line1), "BT  : %s", isBluetoothEnabled() ? "ON" : "OFF");
      const char* items[2] = {line0, line1};
      char footer[28];
      snprintf(footer, sizeof(footer), "IP: %s", ipBuf);
      display::listScreen("Connectivity", items, 2, current.connectivityItem,
                          nullptr, nullptr, footer);
      break;
    }
    case Screen::DisplayConfig: {
      static constexpr const char* kDriverNames[4] = {
          "0: Headless / Web",
          "1: I2C OLED SSD1306",
          "2: I2C LCD PCF8574",
          "3: SPI TFT ILI9341",
      };
      char rows[4][24];
      const char* ptrs[4];
      for (uint8_t i = 0; i < 4; ++i) {
        snprintf(rows[i], sizeof(rows[i]), "%s%s", kDriverNames[i],
                 sysConfig.cfg.displayType == i ? " *" : "");
        ptrs[i] = rows[i];
      }
      display::listScreen("Display HAL", ptrs, 4, current.displayOption,
                          nullptr, nullptr, "OK:Apply  BACK:Menu");
      break;
    }
    case Screen::PinConfig: {
      const SystemConfig& c = sysConfig.cfg;
      char rows[6][24];
      snprintf(rows[0], sizeof(rows[0]), "I2C SDA : GPIO %d", c.i2cSda);
      snprintf(rows[1], sizeof(rows[1]), "I2C SCL : GPIO %d", c.i2cScl);
      snprintf(rows[2], sizeof(rows[2]), "I2C Addr: 0x%02X", c.i2cAddr);
      snprintf(rows[3], sizeof(rows[3]), "TFT CS  : GPIO %d", c.tftCs);
      snprintf(rows[4], sizeof(rows[4]), "TFT DC  : GPIO %d", c.tftDc);
      snprintf(rows[5], sizeof(rows[5]), "TFT RST : GPIO %d", c.tftRst);
      const char* ptrs[6] = {rows[0], rows[1], rows[2], rows[3], rows[4], rows[5]};
      display::listScreen("HAL Pin Config", ptrs, 6, current.pinOption,
                          nullptr, nullptr, "L/R:Edit  OK:Apply");
      break;
    }
    case Screen::ButtonMonitor:
      display::renderButtonMonitor(adc, pin, analogButtonLabel(readAnalogButton(adc)));
      break;
    case Screen::About:
      about::render();
      break;
    case Screen::BluetoothInfo: {
      BluetoothDeviceInfo devices[kMaxNearbyBluetoothDevices];
      const uint8_t count = getNearbyBluetoothDevices(devices, kMaxNearbyBluetoothDevices);
      bluetoothInfo::render(status, devices, count, current.selectedBluetoothDevice);
      break;
    }
    case Screen::Settings:
      settings::render(current.values, current.settingsOption, current.settingsEditing);
      break;
    case Screen::Keyboard: {
      const settings::model::Entry* entry = settings::model::entryAt(current.settingsOption);
      display::keyboard(entry != nullptr ? entry->label : "",
                        settings::textValue(current.values, current.settingsOption),
                        settings::textIsSecret(current.settingsOption), current.keyboardPage,
                        current.keyboardCell);
      break;
    }
#if defined(USE_WIFI)
    case Screen::WifiScan:
      display::wifiScan(current.wifiSelectedNetwork, wifiScanResults(), wifiScanCount(),
                        wifiScanRunning());
      break;
#endif
    case Screen::DinoGame:
    case Screen::FlappyBird:
      games::render(current.screen);
      break;
    case Screen::Insta360Remote:
      display::x3Remote(getX3RemoteStatus());
      break;
    case Screen::Navigation:
      if (isNavigationActive()) navigation::render(getNavigationData(), current.speedFocused);
      else navigation::renderStatus(status, message, speed, cycle);
      break;
#if !defined(USE_WIFI)
    case Screen::WifiScan:
      break;
#endif
  }
}

}  // namespace ui
