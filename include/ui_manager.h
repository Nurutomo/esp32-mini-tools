#pragma once

#include <stdint.h>
#include "input_manager.h"
#include "ui/settings.h"

namespace ui {

enum class Button : uint8_t {
  None = 0,
  One = 0x01,
  Two = 0x02,
  Three = 0x04,
  TwoAndThree = 0x06,
};

enum class Screen : uint8_t {
  Navigation,
  Menu,
  AppsMenu,
  LibsMenu,
  Connectivity,
  DisplayConfig,
  PinConfig,
  RunningApp,
  ButtonMonitor,
  About,
  BluetoothInfo,
  Settings,
  WifiScan,
  Keyboard,
  DinoGame,
  FlappyBird,
  Insta360Remote,
};

struct State {
  Screen screen = Screen::Navigation;
  bool speedFocused = false;
  uint8_t selectedItem = 0;
  uint8_t selectedApp = 0;
  uint8_t selectedLib = 0;
  uint8_t connectivityItem = 0;
  uint8_t displayOption = 0;
  uint8_t pinOption = 0;
  uint8_t selectedBluetoothDevice = 0;
  uint8_t settingsOption = 0;
  bool settingsEditing = false;
  uint8_t keyboardPage = 0;
  uint8_t keyboardCell = 0;
  uint8_t wifiSelectedNetwork = 0;
  settings::Values values;
};

void begin();
void update(uint16_t analogValue, uint32_t now);
void dispatchInput(InputEvent ev);
void tickRunningApp();
bool isRunningApp();
bool launchAppById(const char* idOrTitle);
void setAnalogButtonPin(uint8_t pin);
void setBuzzerPin(uint8_t pin);
const State& state();
// Serial configuration writes through this reference before `save`.
State& editableState();

}  // namespace ui
