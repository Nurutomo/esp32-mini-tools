#include "ui_manager.h"

#include "app_manager.h"
#include "bluetooth_manager.h"
#include "display_hal.h"
#include "fscript_vm.h"
#include "navigation_state.h"
#include "system_config.h"
#include "ui/analog_button.h"
#include "ui/buzzer.h"
#include "ui/games.h"
#include "ui/menu.h"
#include "ui/settings.h"
#if defined(USE_WIFI)
#include "web_portal.h"
#include "wifi_manager.h"
#endif

namespace ui {
namespace {

constexpr uint32_t kSelectLongPressMs = 800;
constexpr uint32_t kButtonDebounceMs = 120;

State gState;
uint32_t gLastActionMs = 0;
uint32_t gButtonTwoDownMs = 0;
Button gPreviousButton = Button::None;
bool gButtonTwoLongHandled = false;

int8_t adjustPin(int8_t cur, int8_t delta, int8_t minPin) {
  const int16_t next = static_cast<int16_t>(cur) + delta;
  const int16_t maxPin = maxBoardGpio();
  if (next < minPin) return minPin;
  if (next > maxPin) return static_cast<int8_t>(maxPin);
  return static_cast<int8_t>(next);
}

void handleBack() {
  buzzer::beep(1400, 70);
  if (gState.screen == Screen::Keyboard) {
    gState.screen = Screen::Settings;
    return;
  }
  if (gState.screen == Screen::Settings) {
    gState.settingsEditing = false;
    gState.screen = Screen::Menu;
    return;
  }
#if defined(USE_WIFI)
  if (gState.screen == Screen::WifiScan) {
    gState.screen = Screen::Settings;
    return;
  }
#endif
  switch (gState.screen) {
    case Screen::Navigation:
    case Screen::AppsMenu:
    case Screen::LibsMenu:
    case Screen::Connectivity:
    case Screen::DisplayConfig:
    case Screen::PinConfig:
    case Screen::BluetoothInfo:
    case Screen::ButtonMonitor:
    case Screen::About:
    case Screen::DinoGame:
    case Screen::FlappyBird:
    case Screen::Insta360Remote:
      gState.screen = Screen::Menu;
      break;
    default:
      gState.screen = Screen::Navigation;
      break;
  }
}

void handleSelect() {
  if (gState.screen == Screen::Insta360Remote) {
    buzzer::beep(2200, 35);
    if (!sendX3Action(X3Action::Shutter)) buzzer::beep(500, 250);
    return;
  }
  buzzer::beep(2200, 35);

  if (gState.screen == Screen::Navigation) {
    if (!isNavigationActive()) {
      gState.screen = Screen::Menu;
    }
    return;
  }

  if (gState.screen == Screen::Keyboard) {
    using Action = settings::model::keyboard::Action;
    const auto cell = settings::model::keyboard::cellAt(gState.keyboardPage, gState.keyboardCell);
    switch (cell.action) {
      case Action::Insert: settings::textAppend(gState.values, gState.settingsOption, cell.ch); break;
      case Action::Space: settings::textAppend(gState.values, gState.settingsOption, ' '); break;
      case Action::Backspace: settings::textErase(gState.values, gState.settingsOption); break;
      case Action::Page:
        gState.keyboardPage = static_cast<uint8_t>((gState.keyboardPage + 1) %
                                                    settings::model::keyboard::pageCount());
        gState.keyboardCell = settings::model::keyboard::clampCell(gState.keyboardPage,
                                                                    gState.keyboardCell);
        break;
      case Action::Done: gState.screen = Screen::Settings; break;
      case Action::Empty: break;
    }
    return;
  }

  if (gState.screen == Screen::Settings) {
    const settings::model::Entry* entry = settings::model::entryAt(gState.settingsOption);
    if (gState.settingsEditing) {
      gState.settingsEditing = false;
      return;
    }
    if (entry != nullptr && entry->kind == settings::model::Kind::Text) {
      gState.keyboardPage = 0;
      gState.keyboardCell = 0;
      gState.screen = Screen::Keyboard;
      return;
    }
    if (entry == nullptr) return;
    if (entry->id == settings::model::Id::Save) {
      if (!settings::save(gState.values)) {
        buzzer::beep(500, 250);
      } else {
        gState.screen = Screen::Menu;
      }
#if defined(USE_WIFI)
    } else if (entry->id == settings::model::Id::WifiNetwork) {
      gState.wifiSelectedNetwork = 0;
      startWifiScan();
      gState.screen = Screen::WifiScan;
    } else if (entry->id == settings::model::Id::WifiConnect) {
      if (!wifiConnect(gState.values.wifi)) buzzer::beep(500, 250);
    } else if (entry->id == settings::model::Id::WifiSaved) {
      settings::cycleProfile(gState.values);
    } else if (entry->id == settings::model::Id::WifiForget) {
      if (!settings::forgetActive(gState.values)) buzzer::beep(500, 250);
#endif
    } else if (settings::model::isEditable(gState.settingsOption)) {
      gState.settingsEditing = true;
    }
    return;
  }

#if defined(USE_WIFI)
  if (gState.screen == Screen::WifiScan) {
    if (const WifiNetwork* network = wifiScanResult(gState.wifiSelectedNetwork)) {
      if (settings::selectNetwork(gState.values, network->ssid)) {
        const WifiCredentials* profile = settings::activeProfile(gState.values);
        const auto security = settings::model::classifySsid(profile->ssid);
        if (settings::model::credentialsComplete(security, profile->password, profile->identity,
                                                 profile->username)) {
          if (!wifiConnect(gState.values.wifi)) buzzer::beep(500, 250);
        }
      }
    }
    gState.screen = Screen::Settings;
    return;
  }
#endif

  if (gState.screen == Screen::AppsMenu) {
    if (appMgr.apps.empty() || gState.selectedApp >= appMgr.apps.size()) return;
    if (appVM.launch(appMgr.apps[gState.selectedApp]) && appVM.isRunning()) {
      gState.screen = Screen::RunningApp;
    }
    return;
  }

  if (gState.screen == Screen::Connectivity) {
    if (gState.connectivityItem == 0) {
#if defined(USE_WIFI)
      const bool nextWifi = !isWifiActive();
      sysConfig.cfg.wifiEnabled = nextWifi;
      setWifiEnabled(nextWifi, sysConfig.cfg);
      if (nextWifi) startWebPortal();
      else stopWebPortal();
      sysConfig.save();
#endif
    } else {
      const bool nextBle = !isBluetoothEnabled();
      sysConfig.cfg.bleEnabled = nextBle;
      setBluetoothEnabled(nextBle);
      sysConfig.save();
    }
    return;
  }

  if (gState.screen == Screen::DisplayConfig) {
    sysConfig.cfg.displayType = gState.displayOption;
    if (gState.displayOption == DISP_OLED_SSD1306 && sysConfig.cfg.i2cAddr == 0x27) {
      sysConfig.cfg.i2cAddr = 0x3C;
    } else if (gState.displayOption == DISP_LCD_I2C && sysConfig.cfg.i2cAddr == 0x3C) {
      sysConfig.cfg.i2cAddr = 0x27;
    }
    sysConfig.save();
    displayHal.applyConfig(sysConfig.cfg);
    return;
  }

  if (gState.screen == Screen::PinConfig) {
    sysConfig.save();
    displayHal.applyConfig(sysConfig.cfg);
    return;
  }

  if (gState.screen != Screen::Menu) return;
  const menu::Item* items = menu::items();
  if (gState.selectedItem >= menu::itemCount()) return;
  gState.screen = items[gState.selectedItem].screen;
  if (gState.screen == Screen::BluetoothInfo) {
    gState.selectedBluetoothDevice = 0;
    startBluetoothScan();
  } else if (gState.screen == Screen::DinoGame || gState.screen == Screen::FlappyBird) {
    games::reset(gState.screen);
  } else if (gState.screen == Screen::Settings) {
    gState.settingsOption = 0;
    gState.settingsEditing = false;
  } else if (gState.screen == Screen::AppsMenu) {
    appMgr.scanPackages();
    gState.selectedApp = 0;
  } else if (gState.screen == Screen::LibsMenu) {
    appMgr.scanPackages();
    gState.selectedLib = 0;
  } else if (gState.screen == Screen::Connectivity) {
    gState.connectivityItem = 0;
  } else if (gState.screen == Screen::DisplayConfig) {
    gState.displayOption = sysConfig.cfg.displayType;
  } else if (gState.screen == Screen::PinConfig) {
    gState.pinOption = 0;
  }
}

void handleDirectional(InputEvent ev) {
  const bool next = (ev == KEY_DOWN || ev == KEY_RIGHT);
  const int8_t delta = next ? 1 : -1;

  if (gState.screen == Screen::Menu) {
    if (ev == KEY_DOWN) menu::moveDown(gState.selectedItem);
    else if (ev == KEY_UP) menu::moveUp(gState.selectedItem);
    else if (ev == KEY_RIGHT) handleSelect();
    return;
  }

  if (gState.screen == Screen::AppsMenu) {
    const size_t n = appMgr.apps.size();
    if (n == 0) return;
    if (ev == KEY_UP) gState.selectedApp = static_cast<uint8_t>((gState.selectedApp + n - 1) % n);
    else if (ev == KEY_DOWN) gState.selectedApp = static_cast<uint8_t>((gState.selectedApp + 1) % n);
    else if (ev == KEY_RIGHT) handleSelect();
    else if (ev == KEY_LEFT) {
      appMgr.deletePackage(appMgr.apps[gState.selectedApp].filename);
      if (gState.selectedApp > 0 && gState.selectedApp >= appMgr.apps.size()) --gState.selectedApp;
    }
    return;
  }

  if (gState.screen == Screen::LibsMenu) {
    const size_t n = appMgr.libs.size();
    if (n == 0) return;
    if (ev == KEY_UP) gState.selectedLib = static_cast<uint8_t>((gState.selectedLib + n - 1) % n);
    else if (ev == KEY_DOWN) gState.selectedLib = static_cast<uint8_t>((gState.selectedLib + 1) % n);
    else if (ev == KEY_LEFT) {
      appMgr.deletePackage(appMgr.libs[gState.selectedLib].filename);
      if (gState.selectedLib > 0 && gState.selectedLib >= appMgr.libs.size()) --gState.selectedLib;
    }
    return;
  }

  if (gState.screen == Screen::Connectivity) {
    if (ev == KEY_UP || ev == KEY_DOWN) {
      gState.connectivityItem = static_cast<uint8_t>((gState.connectivityItem + 1) % 2);
    } else if (ev == KEY_LEFT || ev == KEY_RIGHT) {
      handleSelect();
    }
    return;
  }

  if (gState.screen == Screen::DisplayConfig) {
    if (ev == KEY_UP) gState.displayOption = static_cast<uint8_t>((gState.displayOption + 3) % 4);
    else if (ev == KEY_DOWN) gState.displayOption = static_cast<uint8_t>((gState.displayOption + 1) % 4);
    else if (ev == KEY_RIGHT) handleSelect();
    return;
  }

  if (gState.screen == Screen::PinConfig) {
    if (ev == KEY_UP) gState.pinOption = static_cast<uint8_t>((gState.pinOption + 5) % 6);
    else if (ev == KEY_DOWN) gState.pinOption = static_cast<uint8_t>((gState.pinOption + 1) % 6);
    else if (ev == KEY_LEFT || ev == KEY_RIGHT) {
      SystemConfig& c = sysConfig.cfg;
      if (gState.pinOption == 0) c.i2cSda = adjustPin(c.i2cSda, delta, 0);
      else if (gState.pinOption == 1) c.i2cScl = adjustPin(c.i2cScl, delta, 0);
      else if (gState.pinOption == 2) c.i2cAddr = (c.i2cAddr == 0x3C) ? 0x27 : 0x3C;
      else if (gState.pinOption == 3) c.tftCs = adjustPin(c.tftCs, delta, -1);
      else if (gState.pinOption == 4) c.tftDc = adjustPin(c.tftDc, delta, -1);
      else if (gState.pinOption == 5) c.tftRst = adjustPin(c.tftRst, delta, -1);
    }
    return;
  }

  if (gState.screen == Screen::Insta360Remote && (ev == KEY_DOWN || ev == KEY_UP)) {
    if (!sendX3Action(X3Action::Mode)) buzzer::beep(500, 250);
    return;
  }

  if (gState.screen == Screen::Keyboard) {
    gState.keyboardCell = settings::model::keyboard::step(
        gState.keyboardPage, gState.keyboardCell, next ? 1 : -1);
    return;
  }

  if (gState.screen == Screen::Settings) {
    if (gState.settingsEditing) {
      settings::edit(gState.values, gState.settingsOption, delta, settings::kMaxGpio);
      buzzer::setPin(gState.values.pins.buzzer);
      buzzer::setEnabled(gState.values.pins.buzzerEnabled);
    } else if (next) {
      gState.settingsOption = settings::model::nextIndex(gState.settingsOption);
    } else {
      gState.settingsOption = settings::model::prevIndex(gState.settingsOption);
    }
    return;
  }

#if defined(USE_WIFI)
  if (gState.screen == Screen::WifiScan) {
    const uint8_t count = wifiScanCount();
    if (count > 0) {
      if (next && gState.wifiSelectedNetwork + 1 < count) ++gState.wifiSelectedNetwork;
      else if (!next && gState.wifiSelectedNetwork > 0) --gState.wifiSelectedNetwork;
    }
    return;
  }
#endif

  if (gState.screen == Screen::Navigation) {
    gState.speedFocused = !gState.speedFocused;
    buzzer::beep(1800, 25);
    return;
  }

  if (gState.screen == Screen::BluetoothInfo) {
    BluetoothDeviceInfo devices[kMaxNearbyBluetoothDevices];
    const uint8_t count = getNearbyBluetoothDevices(devices, kMaxNearbyBluetoothDevices);
    if (count > 0) {
      if (next && gState.selectedBluetoothDevice + 1 < count) ++gState.selectedBluetoothDevice;
      else if (!next && gState.selectedBluetoothDevice > 0) --gState.selectedBluetoothDevice;
    }
    return;
  }
}

}  // namespace

void begin() {
  gState = State{};
  settings::load(gState.values);
  buzzer::begin(gState.values.pins.buzzer);
  buzzer::setEnabled(gState.values.pins.buzzerEnabled);
  gLastActionMs = 0;
  gButtonTwoDownMs = 0;
  gPreviousButton = Button::None;
  gButtonTwoLongHandled = false;
  resetAnalogButton();
}

void dispatchInput(InputEvent ev) {
  if (ev == KEY_NONE) return;

  if (gState.screen == Screen::RunningApp) {
    appVM.tick(ev);
    if (!appVM.isRunning()) {
      gState.screen = Screen::AppsMenu;
    }
    return;
  }

  if (ev == KEY_OK) {
    if (gState.screen == Screen::DinoGame || gState.screen == Screen::FlappyBird) {
      games::jump(gState.screen);
    } else {
      handleSelect();
    }
  } else if (ev == KEY_BACK) {
    handleBack();
  } else {
    handleDirectional(ev);
  }
}

void tickRunningApp() {
  if (gState.screen != Screen::RunningApp) return;
  appVM.tick(KEY_NONE);
  if (!appVM.isRunning()) {
    gState.screen = Screen::AppsMenu;
  }
}

bool isRunningApp() {
  return gState.screen == Screen::RunningApp && appVM.isRunning();
}

bool launchAppById(const char* idOrTitle) {
  if (idOrTitle == nullptr || idOrTitle[0] == '\0') return false;
  appMgr.scanPackages();
  const DynamicAppInfo* app = appMgr.findApp(idOrTitle);
  if (app == nullptr) return false;
  if (!appVM.launch(*app)) return false;
  gState.screen = appVM.isRunning() ? Screen::RunningApp : Screen::AppsMenu;
  return true;
}

void update(uint16_t analogValue, uint32_t now) {
  const Button button = readAnalogButton(analogValue);
  if (button == Button::Two && gPreviousButton != Button::Two) {
    gButtonTwoDownMs = now;
    gButtonTwoLongHandled = false;
  }

  if (button == Button::Two && !gButtonTwoLongHandled &&
      now - gButtonTwoDownMs >= kSelectLongPressMs) {
    dispatchInput(KEY_BACK);
    gButtonTwoLongHandled = true;
    gLastActionMs = now;
  }

  if (gPreviousButton == Button::Two && button != Button::Two) {
    if (!gButtonTwoLongHandled && now - gLastActionMs >= kButtonDebounceMs) {
      dispatchInput(KEY_OK);
      gLastActionMs = now;
    }
    gButtonTwoLongHandled = false;
  }

  if (now - gLastActionMs >= kButtonDebounceMs) {
    if (button == Button::One) {
      dispatchInput(KEY_DOWN);
      gLastActionMs = now;
    } else if (button == Button::Three) {
      dispatchInput(KEY_UP);
      gLastActionMs = now;
    } else if (button == Button::TwoAndThree && gPreviousButton != Button::TwoAndThree) {
      dispatchInput(KEY_LEFT);
      gLastActionMs = now;
    }
  }

  gPreviousButton = button;
}

void setAnalogButtonPin(uint8_t pin) {
  gState.values.pins.analogButton = pin;
}

void setBuzzerPin(uint8_t pin) {
  gState.values.pins.buzzer = pin;
  buzzer::setPin(pin);
}

const State& state() { return gState; }
State& editableState() { return gState; }

}  // namespace ui
