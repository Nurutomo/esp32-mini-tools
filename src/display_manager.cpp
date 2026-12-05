#include "display_manager.h"
#include "display_hal.h"
#include "system_config.h"
#include "ui/display_internal.h"
#include "ui/settings.h"
#include "config.h"
#include <Wire.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr uint8_t LED_ON  = LED_ACTIVE_LOW ? LOW : HIGH;
constexpr uint8_t LED_OFF = LED_ACTIVE_LOW ? HIGH : LOW;

// Flash / Invert state
int8_t gFlashCount = -1;
uint32_t gLastFlashMs = 0;
bool gCurrentInvert = false;

// Road-name marquee state (6 px per char: 5 px glyph + 1 px gap)
constexpr int16_t kCharW = 6;
constexpr int16_t kRoadY = 38;
constexpr int16_t kRoadX = 2;
constexpr int16_t kRoadW = OLED_WIDTH - kRoadX;
constexpr int16_t kScrollPxPerTick = 2;
constexpr uint32_t kScrollStepMs = 100;
constexpr uint32_t kScrollPauseMs = 1500;

char gScrollRoad[64] = "";
int16_t gScrollOffsetPx = 0;
uint32_t gScrollStartMs = 0;

int16_t roadTextWidth(const char* road) {
  return static_cast<int16_t>(strlen(road)) * kCharW;
}

int16_t marqueeOffset(const char* road, int16_t textW) {
  if (textW <= kRoadW || strcmp(gScrollRoad, road) != 0) return 0;
  const uint32_t elapsed = millis() - gScrollStartMs;
  const uint32_t ticks = elapsed > kScrollPauseMs
                             ? (elapsed - kScrollPauseMs) / kScrollStepMs
                             : 0;
  const uint32_t maxScroll = static_cast<uint32_t>(textW + kCharW * 2);
  const uint32_t travel = ticks * kScrollPxPerTick;
  return travel >= maxScroll ? 0 : static_cast<int16_t>(travel);
}

void updateRoadScroll(const char* road) {
  const int16_t textW = roadTextWidth(road);
  if (textW <= kRoadW) {
    if (strcmp(gScrollRoad, road) != 0) {
      strncpy(gScrollRoad, road, sizeof(gScrollRoad) - 1);
      gScrollRoad[sizeof(gScrollRoad) - 1] = '\0';
    }
    gScrollOffsetPx = 0;
    return;
  }

  if (strcmp(gScrollRoad, road) != 0) {
    strncpy(gScrollRoad, road, sizeof(gScrollRoad) - 1);
    gScrollRoad[sizeof(gScrollRoad) - 1] = '\0';
    gScrollOffsetPx = 0;
    gScrollStartMs = millis();
  }

  const int16_t offset = marqueeOffset(road, textW);
  if (offset < gScrollOffsetPx) gScrollStartMs = millis();
  gScrollOffsetPx = offset;
}

void renderRoadMarquee(const char* road) {
  const int16_t offset = gScrollOffsetPx;
  const int16_t roadLen = static_cast<int16_t>(strlen(road));
  const int16_t startChar = offset > 0 ? (offset / kCharW) : 0;
  for (int16_t i = startChar; i < roadLen; ++i) {
    const int16_t charX = kRoadX + (i * kCharW) - offset;
    if (charX >= OLED_WIDTH) break;
    displayHal.drawChar(charX, kRoadY, road[i], true, false, 1, false);
  }
}

void handleFlashEffect() {
  if (gFlashCount < 0) return;
  static uint32_t lastToggleMs = 0;
  const uint32_t now = millis();
  if (now - lastToggleMs >= 100) {
    lastToggleMs = now;
    gFlashCount++;
    if (gFlashCount >= 6) {
      gFlashCount = -1;
      displayHal.setInverted(gCurrentInvert);
    } else {
      displayHal.setInverted((gFlashCount % 2) != 0);
    }
  }
}

void drawHeaderBar(const char* title) {
  displayHal.drawText(2, 2, title != nullptr ? title : "", false, 1);
  displayHal.drawLine(0, 12, OLED_WIDTH - 1, 12, true);
}

void drawSelectableRow(int y, int h, const char* label, bool selected) {
  if (selected) {
    displayHal.drawRoundRect(1, y - 1, OLED_WIDTH - 2, h, 2, true, true);
    displayHal.drawText(5, y, label != nullptr ? label : "", true, 1);
  } else {
    displayHal.drawText(5, y, label != nullptr ? label : "", false, 1);
  }
}

}  // namespace

void turnLedOff() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LED_OFF);
}

void turnLedOn() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LED_ON);
}

void prepareForI2C() {
  if (displayHal.isHardwareReady()) return;
  turnLedOff();
}

bool initDisplay(uint8_t sdaPin, uint8_t sclPin) {
  turnLedOff();
  sysConfig.cfg.i2cSda = static_cast<int8_t>(sdaPin);
  sysConfig.cfg.i2cScl = static_cast<int8_t>(sclPin);
  displayHal.applyConfig(sysConfig.cfg);
  return displayHal.isHardwareReady();
}

void renderBootAnimation(uint32_t elapsedMs) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  displayHal.drawText(16, 8, "FlipperESP32 OS", false, 1);
  const int pct = elapsedMs >= 1200 ? 100 : static_cast<int>((elapsedMs * 100) / 1200);
  displayHal.drawProgressBar(14, 27, 100, 14, pct);
  displayHal.drawText(32, 50, "Starting...", false, 1);
  displayHal.flush();
}

bool isDisplayReady() {
  static uint32_t lastProbeMs = 0;
  constexpr uint32_t kHotplugProbeIntervalMs = 1000;
  const uint32_t now = millis();
  if (now - lastProbeMs < kHotplugProbeIntervalMs) {
    return displayHal.isHardwareReady();
  }
  lastProbeMs = now;
  return displayHal.probeHotplug(sysConfig.cfg);
}

bool hasDisplayOutput() {
  return displayHal.hasActiveOutput();
}

uint8_t getDisplayAddress() {
  return displayHal.i2cAddress();
}

void setDisplayInverted(bool invert) {
  gCurrentInvert = invert;
  displayHal.setInverted(invert);
}

void flashBacklight() {
  const uint32_t now = millis();
  if (now > gLastFlashMs + 3000) {
    gLastFlashMs = now;
    gFlashCount = 0;
  }
}

void renderNavHud(const NavigationData& nav, bool speedFocused) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();

  constexpr int16_t kIconX = 2;
  constexpr int16_t kIconY = 2;
  constexpr int16_t kTextX = 36;
  constexpr int16_t kSpeedRight = 126;

  displayHal.clear();

  if (nav.hasIcon) {
    displayHal.drawBitmap(kIconX, kIconY, nav.iconBitmap, 32, 32, true);
  } else {
    displayHal.drawRoundRect(kIconX, kIconY, 28, 28, 4, false, true);
    displayHal.drawLine(16, 25, 16, 12, true);
    displayHal.fillTriangle(16, 5, 9, 14, 23, 14, true);
  }

  displayHal.drawLine(34, 2, 34, 29, true);

  if (!speedFocused) {
    if (nav.distance[0] != '\0') {
      displayHal.drawText(kTextX, 5, nav.distance, false, 2);
    }

    if (isClockSynced()) {
      char timeStr[6], dateStr[6];
      getClockTimeStr(timeStr, sizeof(timeStr));
      getClockDateStr(dateStr, sizeof(dateStr));
      char clockLine[16];
      snprintf(clockLine, sizeof(clockLine), "%s %s", dateStr, timeStr);
      displayHal.drawText(kTextX, 23, clockLine, false, 1);
    }

    if (nav.speed >= 0) {
      char speedText[8];
      snprintf(speedText, sizeof(speedText), "%d", nav.speed);
      const int16_t speedWidth = static_cast<int16_t>(strlen(speedText) * 6 + 16);
      const int16_t speedX = kSpeedRight - speedWidth;
      displayHal.drawRoundRect(speedX, 2, speedWidth, 26, 3, false, true);
      displayHal.drawText(speedX + 2, 5, speedText, false, 1);
      displayHal.drawText(speedX + 2, 17, "kmh", false, 1);
      if (nav.speedLimit > 0 && nav.speed > nav.speedLimit) {
        displayHal.drawRect(speedX - 1, 1, speedWidth + 2, 28, false, true);
      }
    }
  } else {
    if (nav.distance[0] != '\0') {
      char distBuf[10];
      snprintf(distBuf, sizeof(distBuf), "%.8s", nav.distance);
      displayHal.drawText(kTextX, 25, distBuf, false, 1);
    }
    if (isClockSynced()) {
      char timeStr[6];
      getClockTimeStr(timeStr, sizeof(timeStr));
      displayHal.drawText(96, 25, timeStr, false, 1);
    }
    if (nav.speed >= 0) {
      char speedText[8];
      snprintf(speedText, sizeof(speedText), "%d", nav.speed);
      const int16_t speedWidth = static_cast<int16_t>(strlen(speedText) * 12);
      displayHal.drawText(kTextX, 4, speedText, false, 2);
      displayHal.drawText(kTextX + speedWidth + 4, 11, "kmh", false, 1);
      if (nav.speedLimit > 0 && nav.speed > nav.speedLimit) {
        displayHal.drawRect(35, 1, OLED_WIDTH - 36, 31, false, true);
      }
    }
  }

  displayHal.drawLine(0, 33, OLED_WIDTH - 1, 33, true);

  const char* road = nav.nextRoad[0] != '\0' ? nav.nextRoad : "Proceed to route";
  updateRoadScroll(road);
  renderRoadMarquee(road);

  if (nav.nextRoadSub[0] != '\0') {
    displayHal.drawText(2, 47, nav.nextRoadSub, false, 1);
  }

  char tripLine[32] = "";
  size_t pos = 0;
  if (nav.ete[0] != '\0') {
    pos += snprintf(tripLine + pos, sizeof(tripLine) - pos, "%s", nav.ete);
  }
  if (nav.totalDistance[0] != '\0' && pos < sizeof(tripLine) - 1) {
    pos += snprintf(tripLine + pos, sizeof(tripLine) - pos, pos > 0 ? "-%s" : "%s", nav.totalDistance);
  }
  if (nav.eta[0] != '\0' && pos < sizeof(tripLine) - 1) {
    pos += snprintf(tripLine + pos, sizeof(tripLine) - pos, pos > 0 ? "-%s" : "%s", nav.eta);
  }

  if (tripLine[0] != '\0') {
    const int16_t tripY = nav.nextRoadSub[0] != '\0' ? 57 : 47;
    displayHal.drawText(2, tripY, tripLine, false, 1);
  }

  displayHal.flush();

  if (nav.newTurnManeuver) {
    flashBacklight();
    getNavigationData().newTurnManeuver = false;
  }
  handleFlashEffect();
}

void renderGameFrame(bool flappy, int16_t playerY, int16_t obstacleX,
                     int16_t secondaryObstacleX, int16_t obstacleY,
                     int16_t obstacleHeight, int16_t gapTop, int16_t secondaryGapTop,
                     bool birdObstacle, uint32_t score, bool gameOver) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();

  constexpr int16_t kGroundY = 53;
  constexpr int16_t kObstacleW = 7;

  displayHal.clear();
  char hdr[24];
  snprintf(hdr, sizeof(hdr), "%s %lu", flappy ? "Flap" : "Dino", static_cast<unsigned long>(score));
  displayHal.drawText(2, 2, hdr, false, 1);
  displayHal.drawLine(0, kGroundY, OLED_WIDTH - 1, kGroundY, true);

  if (flappy) {
    constexpr int16_t kGapHeight = 28;
    auto drawPipePair = [&](int16_t x, int16_t pipeGapTop) {
      displayHal.drawRect(x, 0, kObstacleW, pipeGapTop, true, true);
      const int16_t lowerHeight = kGroundY - pipeGapTop - kGapHeight;
      if (lowerHeight > 0) {
        displayHal.drawRect(x, pipeGapTop + kGapHeight, kObstacleW, lowerHeight, true, true);
      }
    };
    drawPipePair(obstacleX, gapTop);
    drawPipePair(secondaryObstacleX, secondaryGapTop);
  } else if (birdObstacle) {
    displayHal.drawRect(obstacleX, obstacleY, 10, 5, false, true);
    displayHal.drawLine(obstacleX + 2, obstacleY + 2, obstacleX + 5, obstacleY - 1, true);
    displayHal.drawLine(obstacleX + 5, obstacleY - 1, obstacleX + 8, obstacleY + 2, true);
  } else {
    displayHal.drawRect(obstacleX, obstacleY, kObstacleW, obstacleHeight, true, true);
  }

  displayHal.drawRect(18, playerY, 8, 8, true, true);

  if (gameOver) {
    displayHal.drawRect(20, 20, 88, 18, true, false);
    displayHal.drawRect(20, 20, 88, 18, false, true);
    displayHal.drawText(30, 25, "Game over", false, 1);
  }
  displayHal.flush();
}

void renderStatusScreen(const char* statusText, const char* btMessage, int speed, uint32_t cycle) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();

  displayHal.clear();
  displayHal.drawText(0, 0, "FlipperESP32 OS", true, 1);
  char line[32];
  snprintf(line, sizeof(line), "BT : %s", statusText != nullptr ? statusText : "-");
  displayHal.drawText(0, 12, line, false, 1);

  snprintf(line, sizeof(line), "Msg: %.16s", btMessage != nullptr ? btMessage : "");
  displayHal.drawText(0, 22, line, false, 1);

  if (speed >= 0) {
    snprintf(line, sizeof(line), "Spd: %d km/h", speed);
  } else {
    snprintf(line, sizeof(line), "Cyc: #%lu", static_cast<unsigned long>(cycle));
  }
  displayHal.drawText(0, 32, line, false, 1);

  snprintf(line, sizeof(line), "Up : %lus (%s)", static_cast<unsigned long>(millis() / 1000),
           displayHal.getActiveName());
  displayHal.drawText(0, 42, line, false, 1);
  displayHal.drawText(0, 55, "OK/BACK: Menu", false, 1);

  displayHal.flush();
  handleFlashEffect();
}

namespace ui::display {

void begin() {
  if (!hasDisplayOutput()) return;
  displayHal.clear();
  displayHal.flush();
}

void listScreen(const char* title, const char* const* items, uint8_t count,
                uint8_t selected, const char* emptyLine1, const char* emptyLine2,
                const char* footer) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar(title);

  if (count == 0) {
    if (emptyLine1 != nullptr) displayHal.drawText(2, 22, emptyLine1, false, 1);
    if (emptyLine2 != nullptr) displayHal.drawText(2, 34, emptyLine2, false, 1);
  } else {
    constexpr uint8_t kVisibleItems = 4;
    const uint8_t first = selected >= kVisibleItems ? selected - kVisibleItems + 1 : 0;
    for (uint8_t row = 0; row < kVisibleItems && first + row < count; ++row) {
      const uint8_t index = first + row;
      drawSelectableRow(16 + row * 10, 10, items[index], index == selected);
    }
  }

  if (footer != nullptr) {
    displayHal.drawText(2, 57, footer, false, 1);
  }
  displayHal.flush();
}

void menu(uint8_t selectedItem, const char* const* items, uint8_t itemCount) {
  listScreen("Main menu", items, itemCount, selectedItem,
             nullptr, nullptr, "1/3 Scroll  2 Select");
}

void settings(const ui::settings::Values& values, uint8_t selectedOption, bool editing) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar("Settings");

  uint8_t count = 0;
  const ui::settings::model::Entry* items = ui::settings::model::entries(count);
  constexpr uint8_t kVisibleItems = 4;
  const uint8_t first = selectedOption >= kVisibleItems ? selectedOption - kVisibleItems + 1 : 0;
  for (uint8_t row = 0; row < kVisibleItems && first + row < count; ++row) {
    const uint8_t index = first + row;
    drawSelectableRow(15 + row * 9, 9, items[index].label, index == selectedOption);
  }

  displayHal.drawLine(0, 53, OLED_WIDTH - 1, 53, true);
  char buffer[40];
  const char* shown = ui::settings::valueText(values, selectedOption, buffer, sizeof(buffer));
  char footer[24];
  if (editing) snprintf(footer, sizeof(footer), "<%.18s>", shown);
  else         snprintf(footer, sizeof(footer), "%.20s", shown);
  displayHal.drawText(2, 56, footer, false, 1);
  displayHal.flush();
}

void keyboard(const char* label, const char* text, bool secret, uint8_t page, uint8_t cell) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();

  char titleBuf[16];
  snprintf(titleBuf, sizeof(titleBuf), "%.15s", label != nullptr ? label : "");
  displayHal.drawText(2, 2, titleBuf, false, 1);

  using namespace ui::settings::model::keyboard;
  const char* pLabel = pageLabel(page);
  displayHal.drawText(OLED_WIDTH - 2 - 6 * static_cast<int>(strlen(pLabel)), 2, pLabel, false, 1);
  displayHal.drawLine(0, 11, OLED_WIDTH - 1, 11, true);

  constexpr int16_t kGridX = 4;
  constexpr int16_t kGridY = 13;
  constexpr int16_t kCellW = 12;
  constexpr int16_t kCellH = 9;
  for (uint8_t index = 0; index < kCells; ++index) {
    const Cell key = cellAt(page, index);
    if (key.action == Action::Empty) continue;
    int16_t x;
    int16_t y;
    int16_t w = kCellW;
    if (index < kCharCells) {
      x = kGridX + (index % kCols) * kCellW;
      y = kGridY + (index / kCols) * kCellH;
    } else {
      constexpr int16_t kKeyW = 30;
      w = kKeyW;
      x = static_cast<int16_t>(2 + (index - kCharCells) * (kKeyW + 1));
      y = 42;
    }
    const bool focused = (index == cell);
    if (focused) displayHal.drawRoundRect(x, y, w, kCellH, 2, true, true);
    if (index < kCharCells) {
      displayHal.drawChar(x + 3, y + 1, key.ch, !focused, focused, 1, false);
    } else {
      static constexpr const char* kControlLabels[] = {"SP", "DEL", "PG", "OK"};
      const char* controlLabel = kControlLabels[index - kCharCells];
      const int tx = x + (w - 6 * static_cast<int>(strlen(controlLabel))) / 2;
      int cx = tx;
      for (const char* p = controlLabel; *p != '\0'; ++p) {
        displayHal.drawChar(cx, y + 1, *p, !focused, focused, 1, false);
        cx += 6;
      }
    }
  }

  displayHal.drawLine(0, 53, OLED_WIDTH - 1, 53, true);
  constexpr uint8_t kFooterChars = 20;
  const size_t length = text != nullptr ? strlen(text) : 0;
  const size_t start = length > kFooterChars ? length - kFooterChars : 0;
  char footer[24];
  if (length == 0) {
    snprintf(footer, sizeof(footer), "%s", secret ? "(type a password)" : "(empty)");
  } else {
    size_t out = 0;
    for (size_t i = start; i < length && out < sizeof(footer) - 1; ++i) {
      footer[out++] = secret ? '*' : text[i];
    }
    footer[out] = '\0';
  }
  displayHal.drawText(2, 56, footer, false, 1);
  displayHal.flush();
}

void buttonMonitor(uint16_t analogValue, uint8_t activePin, const char* label) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar("Button monitor");
  char buf[32];
  snprintf(buf, sizeof(buf), "GPIO %u  ADC %u", activePin, analogValue);
  displayHal.drawText(2, 23, buf, false, 1);
  displayHal.drawText(2, 39, label != nullptr ? label : "NONE", false, 2);
  displayHal.flush();
}

void text(const char* title, const char* body) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar(title);
  displayHal.drawText(2, 23, body != nullptr ? body : "", false, 1);
  displayHal.flush();
}

void textLines(const char* title, const char* const* lines, uint8_t count,
               const char* footer) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar(title);
  for (uint8_t i = 0; i < count && i < 4; ++i) {
    displayHal.drawText(2, 18 + i * 9, lines[i] != nullptr ? lines[i] : "", false, 1);
  }
  if (footer != nullptr) displayHal.drawText(2, 57, footer, false, 1);
  displayHal.flush();
}

void text(const char* title, const char* body, const BluetoothDeviceInfo* devices, uint8_t count,
          uint8_t selectedDevice) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar(title);
  if (count == 0) {
    displayHal.drawText(2, 23, "Scanning...", false, 1);
    displayHal.drawText(2, 36, body != nullptr ? body : "", false, 1);
  } else {
    const uint8_t first = selectedDevice > 2 ? selectedDevice - 2 : 0;
    char rowBuf[28];
    for (uint8_t row = 0; row < 4 && first + row < count; ++row) {
      const uint8_t index = first + row;
      snprintf(rowBuf, sizeof(rowBuf), "%.13s %ddB", devices[index].name, devices[index].rssi);
      drawSelectableRow(17 + row * 9, 9, rowBuf, index == selectedDevice);
    }
    displayHal.drawText(2, 57, "1/3 Browse  2 Back", false, 1);
  }
  displayHal.flush();
}

#if defined(USE_WIFI)
void wifiScan(uint8_t selected, const WifiNetwork* networks, uint8_t count, bool scanning) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar(scanning ? "Wi-Fi scan..." : "Wi-Fi networks");
  if (count == 0) {
    displayHal.drawText(2, 26, scanning ? "Searching..." : "No networks", false, 1);
  } else {
    const uint8_t first = selected > 3 ? selected - 3 : 0;
    char rowBuf[28];
    for (uint8_t row = 0; row < 4 && first + row < count; ++row) {
      const uint8_t index = first + row;
      snprintf(rowBuf, sizeof(rowBuf), "%.14s %d", networks[index].ssid, networks[index].rssi);
      drawSelectableRow(17 + row * 9, 9, rowBuf, index == selected);
    }
  }
  displayHal.drawText(2, 57, "1/3 Scroll  2 Select", false, 1);
  displayHal.flush();
}
#endif

void x3Remote(const char* status) {
  if (!hasDisplayOutput()) return;
  prepareForI2C();
  displayHal.clear();
  drawHeaderBar("Insta360 remote");
  displayHal.drawText(2, 22, status != nullptr ? status : "", false, 1);
  displayHal.drawText(2, 36, "Btn1 Mode", false, 1);
  displayHal.drawText(2, 46, "Btn2 Shutter", false, 1);
  displayHal.drawText(2, 56, "Hold Btn2 Back", false, 1);
  displayHal.flush();
}

}  // namespace ui::display

void updateDisplay(const char* statusText, const char* btMessage, uint32_t cycle) {
  if (!hasDisplayOutput()) return;

  const NavigationData& nav = getNavigationData();
  if (isNavigationActive()) {
    renderNavHud(nav);
  } else {
    renderStatusScreen(statusText, btMessage, nav.speed, cycle);
  }
}
