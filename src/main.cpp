#include <Arduino.h>
#include "app_manager.h"
#include "bluetooth_manager.h"
#include "config.h"
#include "display_hal.h"
#include "display_manager.h"
#include "input_manager.h"
#include "kernel_cli.h"
#include "navigation_state.h"
#include "system_config.h"
#include "ui.h"
#include "ui/buzzer.h"
#include "ui/settings.h"
#include "ui_manager.h"
#if defined(USE_WIFI)
#include "web_portal.h"
#include "wifi_manager.h"
#endif

namespace {

constexpr char kDeviceName[] = "ESP32-OLED";
constexpr uint32_t kBlinkDelayMs = 250;
constexpr uint32_t kDisplayIntervalMs = 25;
constexpr uint32_t kAnalogReadIntervalMs = 25;
constexpr uint16_t kBootMelodyHz[] = {659, 784, 988, 1319};
constexpr uint16_t kBootNoteMs = 90;
constexpr uint16_t kBootGapMs = 35;
constexpr size_t kSerialCommandSize = 512;
constexpr size_t kCommandResponseSize = 4096;

volatile uint8_t gRequestedAnalogPin = ui::settings::kDefaultAnalogButtonPin;
volatile uint8_t gActiveAnalogPin = ui::settings::kDefaultAnalogButtonPin;
volatile uint16_t gAnalogInputValue = 0;
char gSerialCommand[kSerialCommandSize];
size_t gSerialCommandLength = 0;
char gCommandResponse[kCommandResponseSize];

void analogInputTask(void* parameter) {
  (void)parameter;
  uint8_t configuredPin = 0xFF;
  for (;;) {
    const uint8_t requestedPin = gRequestedAnalogPin;
    if (requestedPin != configuredPin) {
      pinMode(requestedPin, INPUT);
      configuredPin = requestedPin;
      gActiveAnalogPin = configuredPin;
    }
    gAnalogInputValue = static_cast<uint16_t>(analogRead(configuredPin));
    vTaskDelay(pdMS_TO_TICKS(kAnalogReadIntervalMs));
  }
}

void onAnalogPinRequested(uint8_t pin) {
  gRequestedAnalogPin = pin;
}

void provideAnalogState(uint8_t* activePinOut, uint16_t* valueOut) {
  if (activePinOut != nullptr) *activePinOut = gActiveAnalogPin;
  if (valueOut != nullptr) *valueOut = gAnalogInputValue;
}

void pollSerialCommands() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (gSerialCommandLength > 0) {
        gSerialCommand[gSerialCommandLength] = '\0';
        gCommandResponse[0] = '\0';
        if (!executeKernelCommand(gSerialCommand, gCommandResponse, sizeof(gCommandResponse))) {
          Serial.println("Unknown command. Use 'help' for the command list.");
        }
        gSerialCommandLength = 0;
      }
    } else if (gSerialCommandLength < sizeof(gSerialCommand) - 1) {
      gSerialCommand[gSerialCommandLength++] = c;
    } else {
      gSerialCommandLength = 0;
      Serial.println("Serial command too long; discarded.");
    }
  }
}

void onBluetoothPacket(const char* packet, size_t len) {
  const bool wasNavigationActive = isNavigationActive();
  const bool wasNewTurn = getNavigationData().newTurnManeuver;
  const bool recognized = processNavigationBinary(reinterpret_cast<const uint8_t*>(packet), len);
  if (recognized) {
    const NavigationData& nav = getNavigationData();
    if (nav.active && (!wasNavigationActive || (!wasNewTurn && nav.newTurnManeuver))) {
      ui::buzzer::beep(330, 180);
    }
    if (Serial.availableForWrite() > 0) {
      Serial.printf("[NAV RX] Road: '%s' | Dist: '%s' | Speed: %d km/h\n",
                    nav.nextRoad, nav.distance, nav.speed);
    }
    return;
  }

  // Allow FlipperOS CLI commands over BLE (prefixed with "os:" or multi-char kernel commands),
  // while keeping ordinary text messages routed to the status screen.
  if (strncmp(packet, "os:", 3) == 0) {
    gCommandResponse[0] = '\0';
    executeKernelCommand(packet + 3, gCommandResponse, sizeof(gCommandResponse));
    if (gCommandResponse[0] != '\0') sendBluetoothResponse(gCommandResponse);
    return;
  }
  if (len > 1) {
    gCommandResponse[0] = '\0';
    if (executeKernelCommand(packet, gCommandResponse, sizeof(gCommandResponse))) {
      if (gCommandResponse[0] != '\0') sendBluetoothResponse(gCommandResponse);
      return;
    }
  }

  setLastTextMessage(packet, len);
}

}  // namespace

void setup() {
  Serial.begin(115200);
#if defined(ARDUINO_USB_CDC_ON_BOOT) && (ARDUINO_USB_CDC_ON_BOOT > 0)
  Serial.setTxTimeoutMs(0);
#endif
  delay(500);

  turnLedOff();

  // 1. Load hardware HAL & UI settings from NVS
  sysConfig.begin();
  ui::begin();
  setKernelCliAnalogCallbacks(onAnalogPinRequested, provideAnalogState);

  // 2. Initialize Display HAL, Input HAL & LittleFS App/Library Manager
  displayHal.applyConfig(sysConfig.cfg);
  inputMgr.applyConfig(sysConfig.cfg);
  appMgr.begin();

  // 3. Boot melody & animation
  const uint32_t bootStartedMs = millis();
  for (uint8_t note = 0; note < sizeof(kBootMelodyHz) / sizeof(kBootMelodyHz[0]); ++note) {
    ui::buzzer::beep(kBootMelodyHz[note], kBootNoteMs);
    const uint32_t noteEndMs = millis() + kBootNoteMs + kBootGapMs;
    while (static_cast<int32_t>(millis() - noteEndMs) < 0) {
      ui::buzzer::update(millis());
      if (hasDisplayOutput()) renderBootAnimation(millis() - bootStartedMs);
      delay(5);
    }
  }
  ui::buzzer::stop();

  // 4. Start background analog ladder sampler
  gRequestedAnalogPin = ui::state().values.pins.analogButton;
  gActiveAnalogPin = ui::state().values.pins.analogButton;
  pinMode(gActiveAnalogPin, INPUT);
  xTaskCreate(analogInputTask, "analog-input", 2048, nullptr, 1, nullptr);

  Serial.println();
  Serial.println("==========================================");
  Serial.println("    FlipperESP32 OS & Mini Tools Ready    ");
  Serial.printf ("  Chip Model   : %s (Rev %d)\n", ESP.getChipModel(), ESP.getChipRevision());
  Serial.printf ("  Display HAL  : %s (HW: %s)\n",
                displayHal.getActiveName(), displayHal.isHardwareReady() ? "YES" : "NO");
  Serial.printf ("  I2C Pins     : SDA=%d, SCL=%d (0x%02X)\n",
                sysConfig.cfg.i2cSda, sysConfig.cfg.i2cScl, sysConfig.cfg.i2cAddr);
  Serial.printf ("  Apps / Libs  : %u / %u\n",
                static_cast<unsigned>(appMgr.apps.size()),
                static_cast<unsigned>(appMgr.libs.size()));
  Serial.println("==========================================");

  // 5. Initialize Connectivity (Bluetooth & Wi-Fi AP/STA + Web Portal)
  configureBluetooth(kDeviceName, onBluetoothPacket);
  setBluetoothEnabled(sysConfig.cfg.bleEnabled);

#if defined(USE_WIFI)
  setWifiEnabled(sysConfig.cfg.wifiEnabled, sysConfig.cfg);
  if (isWifiActive()) {
    startWebPortal();
    wifiAutoConnect(ui::state().values.wifi);
    char ipBuf[24];
    wifiGetIpAddress(ipBuf, sizeof(ipBuf));
    Serial.printf("[KERNEL] Web Portal: http://%s (AP: %s)\n", ipBuf, sysConfig.cfg.apSsid);
  }
#endif

  Serial.println("[KERNEL] Boot complete! Type 'help' in Serial Monitor.");
}

void loop() {
  const uint32_t now = millis();

  pollSerialCommands();
  updateBluetooth();
#if defined(USE_WIFI)
  updateWifi(now);
  updateWebPortal();
#endif
  ui::buzzer::update(now);

  // Unified input handling: physical GPIO D-pad / Web / Serial + analog resistor ladder
  const InputEvent ev = inputMgr.poll(sysConfig.cfg);
  if (ev != KEY_NONE) {
    ui::dispatchInput(ev);
  }
  ui::update(gAnalogInputValue, now);

  if (ui::isRunningApp()) {
    ui::tickRunningApp();
    delay(5);
    return;
  }

  const bool hwReady = isDisplayReady();
  if (hwReady || displayHal.activeType() == DISP_NONE) {
    static uint32_t lastDisplayMs = 0;
    static uint32_t cycleCount = 0;

    if (now - lastDisplayMs >= kDisplayIntervalMs) {
      lastDisplayMs = now;
      cycleCount++;

      const ui::State& uiState = ui::state();
      ui::renderScreen(uiState, gAnalogInputValue, gActiveAnalogPin, getBluetoothStatus(),
                       getLastTextMessage(), getNavigationData().speed, cycleCount);
    }
  } else {
    static uint32_t lastBlinkMs = 0;
    static bool ledState = false;
    if (now - lastBlinkMs >= kBlinkDelayMs) {
      lastBlinkMs = now;
      ledState = !ledState;
      if (ledState) turnLedOn();
      else turnLedOff();
    }
  }

  delay(5);
}
