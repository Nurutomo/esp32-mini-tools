#include "menu.h"

#include "display_internal.h"

namespace ui {
namespace menu {
namespace {

constexpr Item kItems[] = {
    {"Navigation", Screen::Navigation},
    {"Apps (.fapp)", Screen::AppsMenu},
    {"DynLibs (.flib)", Screen::LibsMenu},
    {"WiFi & BLE", Screen::Connectivity},
    {"Display HAL", Screen::DisplayConfig},
    {"Pinout HAL", Screen::PinConfig},
    {"Settings", Screen::Settings},
    {"Button monitor", Screen::ButtonMonitor},
    {"Bluetooth info", Screen::BluetoothInfo},
    {"Dino Run", Screen::DinoGame},
    {"Flappy Bird", Screen::FlappyBird},
    {"Insta360 remote", Screen::Insta360Remote},
    {"About", Screen::About},
};

}  // namespace

const Item* items() { return kItems; }
uint8_t itemCount() { return sizeof(kItems) / sizeof(kItems[0]); }

void moveUp(uint8_t& selectedItem) {
  if (selectedItem > 0) --selectedItem;
}

void moveDown(uint8_t& selectedItem) {
  if (selectedItem + 1 < itemCount()) ++selectedItem;
}

void render(uint8_t selectedItem) {
  const Item* menuItems = items();
  const uint8_t count = itemCount();
  const char* labels[sizeof(kItems) / sizeof(kItems[0])];
  for (uint8_t i = 0; i < count; ++i) labels[i] = menuItems[i].label;
  display::menu(selectedItem, labels, count);
}

}  // namespace menu
}  // namespace ui
