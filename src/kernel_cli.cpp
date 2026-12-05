#include "kernel_cli.h"

#include <Arduino.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_manager.h"
#include "bluetooth_manager.h"
#include "config.h"
#include "display_hal.h"
#include "fscript_vm.h"
#include "input_manager.h"
#include "system_config.h"
#include "ui/buzzer.h"
#include "ui/settings.h"
#include "ui_manager.h"
#if defined(USE_WIFI)
#include "web_portal.h"
#include "wifi_manager.h"
#endif

namespace {

AnalogPinChangeCallback gOnAnalogPinChange = nullptr;
AnalogValueProvider gGetAnalog = nullptr;

bool isValidOutputPin(long pin) {
#if defined(CONFIG_IDF_TARGET_ESP32C3)
  return pin >= 0 && pin <= 21;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  return pin >= 0 && pin <= 48;
#else
  return pin >= 0 && pin <= 33;
#endif
}

bool isAdcCapablePin(long pin) {
#if defined(CONFIG_IDF_TARGET_ESP32C3)
  return pin >= 0 && pin <= 5;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  return pin >= 1 && pin <= 20;
#else
  return pin >= 0 && pin <= 39;
#endif
}

void writeResp(char* out, size_t size, const char* msg) {
  if (out != nullptr && size > 0) {
    snprintf(out, size, "%s", msg != nullptr ? msg : "");
  }
}

void printHelp(char* out, size_t outSize) {
  uint8_t activeAnalog = 0;
  uint16_t analogVal = 0;
  if (gGetAnalog != nullptr) gGetAnalog(&activeAnalog, &analogVal);

  Serial.printf("Analog input: GPIO %u, value %u | Buzzer: GPIO %u\n",
                activeAnalog, analogVal, ui::buzzer::pin());
  Serial.printf("Display HAL : %s (HW: %s)\n",
                displayHal.getActiveName(), displayHal.isHardwareReady() ? "YES" : "NO");
  const char* helpText =
      "=== FlipperESP32 OS Commands ===\n"
      "list | run <id> | stop | export <path> | import <file>|<code> | del <path> | reset_pkgs\n"
      "disp <0..3> (0=None,1=OLED,2=LCD,3=ILI9341) | screen | w/a/s/d/e/q\n"
      "pins i2c <sda> <scl> [addr] | pins tft <cs> <dc> <rst> <mosi> <sclk> [miso] [bl]\n"
      "pins btn <up> <down> <left> <right> <ok> <back> (-1 disables)\n"
      "ble on|off | apin <GPIO> | bpin <GPIO> | save | beep\n"
      "wifi [on|off|scan|connect|disconnect|list|forget|save|select <ssid>|ssid|pass|id|user <val>]\n";
  Serial.print(helpText);
  writeResp(out, outSize, helpText);
}

}  // namespace

void setKernelCliAnalogCallbacks(AnalogPinChangeCallback onPinChange, AnalogValueProvider getAnalog) {
  gOnAnalogPinChange = onPinChange;
  gGetAnalog = getAnalog;
}

bool executeKernelCommand(const char* cmdLine, char* responseOut, size_t responseSize) {
  if (cmdLine == nullptr) return false;
  String cmd(cmdLine);
  cmd.trim();
  if (cmd.length() == 0) return false;

  if (cmd == "help" || cmd == "apin?") {
    printHelp(responseOut, responseSize);
    return true;
  }

  if (cmd == "list") {
    String out = "--- APPS ---\n";
    for (const auto& a : appMgr.apps) {
      out += "  ";
      out += a.id.c_str();
      out += " (";
      out += a.filename.c_str();
      out += ")\n";
    }
    out += "--- DYNAMIC LIBS ---\n";
    for (const auto& l : appMgr.libs) {
      out += "  ";
      out += l.id.c_str();
      out += " (";
      out += l.filename.c_str();
      out += ")\n";
    }
    Serial.print(out);
    writeResp(responseOut, responseSize, out.c_str());
    return true;
  }

  if (cmd.startsWith("run ")) {
    String id = cmd.substring(4);
    id.trim();
    const bool ok = ui::launchAppById(id.c_str());
    String res = ok ? ("Launched " + id) : ("App not found: " + id);
    Serial.println(res);
    writeResp(responseOut, responseSize, res.c_str());
    return true;
  }

  if (cmd == "stop") {
    appVM.stop();
    writeResp(responseOut, responseSize, "App stopped");
    Serial.println("App stopped");
    return true;
  }

  if (cmd.startsWith("export ")) {
    String p = cmd.substring(7);
    p.trim();
    std::string data = appMgr.exportPackage(p.c_str());
    Serial.println("=== BEGIN EXPORT: " + p + " ===");
    Serial.println(data.c_str());
    Serial.println("=== END EXPORT ===");
    writeResp(responseOut, responseSize, data.c_str());
    return true;
  }

  if (cmd.startsWith("import ")) {
    const int sep = cmd.indexOf('|');
    if (sep > 7) {
      String fname = cmd.substring(7, sep);
      fname.trim();
      String body = cmd.substring(sep + 1);
      body.replace("\\n", "\n");
      const bool ok = appMgr.importPackage(fname.c_str(), body.c_str());
      String res = ok ? ("Imported: " + fname) : "Import failed";
      Serial.println(res);
      writeResp(responseOut, responseSize, res.c_str());
      return true;
    }
    writeResp(responseOut, responseSize, "Usage: import <file>|<code>");
    return true;
  }

  if (cmd.startsWith("del ")) {
    String p = cmd.substring(4);
    p.trim();
    const bool ok = appMgr.deletePackage(p.c_str());
    String res = ok ? ("Deleted: " + p) : "Not found";
    Serial.println(res);
    writeResp(responseOut, responseSize, res.c_str());
    return true;
  }

  if (cmd == "reset_pkgs") {
    appMgr.provisionBuiltInPackages(true);
    appMgr.scanPackages();
    writeResp(responseOut, responseSize, "Built-in packages restored");
    Serial.println("Built-in packages restored");
    return true;
  }

  if (cmd == "ble on" || cmd == "bt on") {
    sysConfig.cfg.bleEnabled = true;
    setBluetoothEnabled(true);
    sysConfig.save();
    writeResp(responseOut, responseSize, "Bluetooth ON");
    return true;
  }

  if (cmd == "ble off" || cmd == "bt off") {
    sysConfig.cfg.bleEnabled = false;
    setBluetoothEnabled(false);
    sysConfig.save();
    writeResp(responseOut, responseSize, "Bluetooth OFF");
    return true;
  }

  if (cmd.startsWith("disp ")) {
    const long t = strtol(cmd.c_str() + 5, nullptr, 10);
    sysConfig.cfg.displayType = static_cast<uint8_t>(constrain(t, 0L, 3L));
    sysConfig.save();
    displayHal.applyConfig(sysConfig.cfg);
    char buf[64];
    snprintf(buf, sizeof(buf), "Display switched: %s", displayHal.getActiveName());
    Serial.println(buf);
    writeResp(responseOut, responseSize, buf);
    return true;
  }

  if (cmd.startsWith("pins i2c ")) {
    int sda = 0, scl = 0, addr = sysConfig.cfg.i2cAddr;
    const int parsed = sscanf(cmd.c_str() + 9, "%d %d %i", &sda, &scl, &addr);
    if (parsed >= 2) {
      sysConfig.cfg.i2cSda = static_cast<int8_t>(sda);
      sysConfig.cfg.i2cScl = static_cast<int8_t>(scl);
      if (parsed >= 3) sysConfig.cfg.i2cAddr = static_cast<uint8_t>(addr);
      sysConfig.save();
      displayHal.applyConfig(sysConfig.cfg);
      writeResp(responseOut, responseSize, "I2C pins updated");
      Serial.println("I2C pins updated");
      return true;
    }
    writeResp(responseOut, responseSize, "Usage: pins i2c <sda> <scl> [addr]");
    return true;
  }

  if (cmd.startsWith("pins tft ")) {
    int cs = 0, dc = 0, rst = 0, mosi = 0, sclk = 0;
    int miso = sysConfig.cfg.spiMiso, bl = sysConfig.cfg.tftBl;
    const int parsed = sscanf(cmd.c_str() + 9, "%d %d %d %d %d %d %d",
                              &cs, &dc, &rst, &mosi, &sclk, &miso, &bl);
    if (parsed >= 5) {
      sysConfig.cfg.tftCs   = static_cast<int8_t>(cs);
      sysConfig.cfg.tftDc   = static_cast<int8_t>(dc);
      sysConfig.cfg.tftRst  = static_cast<int8_t>(rst);
      sysConfig.cfg.spiMosi = static_cast<int8_t>(mosi);
      sysConfig.cfg.spiSclk = static_cast<int8_t>(sclk);
      if (parsed >= 6) sysConfig.cfg.spiMiso = static_cast<int8_t>(miso);
      if (parsed >= 7) sysConfig.cfg.tftBl = static_cast<int8_t>(bl);
      sysConfig.save();
      displayHal.applyConfig(sysConfig.cfg);
      writeResp(responseOut, responseSize, "TFT pins updated");
      Serial.println("TFT pins updated");
      return true;
    }
    writeResp(responseOut, responseSize, "Usage: pins tft <cs> <dc> <rst> <mosi> <sclk> [miso] [bl]");
    return true;
  }

  if (cmd.startsWith("pins btn ")) {
    int u, d, l, r, ok, bk;
    if (sscanf(cmd.c_str() + 9, "%d %d %d %d %d %d", &u, &d, &l, &r, &ok, &bk) == 6) {
      sysConfig.cfg.btnUp    = static_cast<int8_t>(u);
      sysConfig.cfg.btnDown  = static_cast<int8_t>(d);
      sysConfig.cfg.btnLeft  = static_cast<int8_t>(l);
      sysConfig.cfg.btnRight = static_cast<int8_t>(r);
      sysConfig.cfg.btnOk    = static_cast<int8_t>(ok);
      sysConfig.cfg.btnBack  = static_cast<int8_t>(bk);
      sysConfig.save();
      inputMgr.applyConfig(sysConfig.cfg);
      writeResp(responseOut, responseSize, "Button pins updated");
      Serial.println("Button pins updated");
      return true;
    }
    writeResp(responseOut, responseSize, "Usage: pins btn <up> <down> <left> <right> <ok> <back>");
    return true;
  }

  if (cmd == "screen") {
    String s = displayHal.getMirrorString();
    Serial.println("--- SCREEN ---\n" + s + "--------------");
    writeResp(responseOut, responseSize, s.c_str());
    return true;
  }

  if (cmd == "w") { inputMgr.inject(KEY_UP);    writeResp(responseOut, responseSize, "UP"); return true; }
  if (cmd == "s") { inputMgr.inject(KEY_DOWN);  writeResp(responseOut, responseSize, "DOWN"); return true; }
  if (cmd == "a") { inputMgr.inject(KEY_LEFT);  writeResp(responseOut, responseSize, "LEFT"); return true; }
  if (cmd == "d") { inputMgr.inject(KEY_RIGHT); writeResp(responseOut, responseSize, "RIGHT"); return true; }
  if (cmd == "e") { inputMgr.inject(KEY_OK);    writeResp(responseOut, responseSize, "OK"); return true; }
  if (cmd == "q") { inputMgr.inject(KEY_BACK);  writeResp(responseOut, responseSize, "BACK"); return true; }

  if (cmd == "save") {
    const ui::State& state = ui::state();
    const bool ok = ui::settings::save(state.values);
    sysConfig.save();
    const char* msg = ok ? "Settings saved to flash" : "Failed to save settings";
    Serial.println(msg);
    writeResp(responseOut, responseSize, msg);
    return true;
  }

  if (cmd == "beep") {
    ui::buzzer::beep(2000, 150);
    Serial.println("Buzzer test beep");
    writeResp(responseOut, responseSize, "Buzzer test beep");
    return true;
  }

  if (cmd.startsWith("bpin ")) {
    char* end = nullptr;
    const long pin = strtol(cmd.c_str() + 5, &end, 10);
    uint8_t activeAnalog = 0;
    if (gGetAnalog != nullptr) gGetAnalog(&activeAnalog, nullptr);
    if (end == cmd.c_str() + 5 || *end != '\0' || !isValidOutputPin(pin) ||
        pin == activeAnalog || pin == sysConfig.cfg.i2cSda ||
        pin == sysConfig.cfg.i2cScl || pin == LED_PIN) {
      Serial.println("Usage: bpin <available output GPIO>");
      writeResp(responseOut, responseSize, "Invalid buzzer GPIO");
      return true;
    }
    ui::setBuzzerPin(static_cast<uint8_t>(pin));
    Serial.printf("Buzzer pin set to GPIO %ld\n", pin);
    writeResp(responseOut, responseSize, "Buzzer pin updated");
    return true;
  }

  if (cmd.startsWith("apin ")) {
    char* end = nullptr;
    const long pin = strtol(cmd.c_str() + 5, &end, 10);
    if (end == cmd.c_str() + 5 || *end != '\0' || !isAdcCapablePin(pin)) {
      Serial.println("Usage: apin <ADC-capable GPIO>");
      writeResp(responseOut, responseSize, "Invalid ADC GPIO");
      return true;
    }
    if (pin == ui::buzzer::pin() || pin == sysConfig.cfg.i2cSda ||
        pin == sysConfig.cfg.i2cScl || pin == LED_PIN) {
      Serial.println("ADC pin conflicts with buzzer, I2C, or LED GPIO");
      writeResp(responseOut, responseSize, "ADC pin conflict");
      return true;
    }
    if (gOnAnalogPinChange != nullptr) gOnAnalogPinChange(static_cast<uint8_t>(pin));
    ui::setAnalogButtonPin(static_cast<uint8_t>(pin));
    Serial.printf("Analog input pin requested: GPIO %ld\n", pin);
    writeResp(responseOut, responseSize, "Analog pin updated");
    return true;
  }

#if defined(USE_WIFI)
  if (cmd == "wifi" || cmd.startsWith("wifi ")) {
    String arg = cmd.length() > 4 ? cmd.substring(5) : "";
    arg.trim();
    if (arg.length() == 0) {
      const ui::settings::Values& values = ui::state().values;
      const WifiCredentials* profile = ui::settings::activeProfile(values);
      char ipBuf[24];
      wifiGetIpAddress(ipBuf, sizeof(ipBuf));
      char buf[128];
      snprintf(buf, sizeof(buf), "Wi-Fi: %s | IP: %s | profile %u/%u (%s)",
               wifiStatusText(), ipBuf,
               values.wifi.count == 0 ? 0 : values.wifi.active + 1,
               values.wifi.count, profile->ssid);
      Serial.println(buf);
      writeResp(responseOut, responseSize, buf);
      return true;
    }
    if (arg == "on") {
      sysConfig.cfg.wifiEnabled = true;
      setWifiEnabled(true, sysConfig.cfg);
      startWebPortal();
      sysConfig.save();
      writeResp(responseOut, responseSize, "WiFi ON");
      return true;
    }
    if (arg == "off") {
      sysConfig.cfg.wifiEnabled = false;
      stopWebPortal();
      setWifiEnabled(false, sysConfig.cfg);
      sysConfig.save();
      writeResp(responseOut, responseSize, "WiFi OFF");
      return true;
    }
    if (arg.startsWith("select ")) {
      String ssid = arg.substring(7);
      if (ssid.length() > 0 && ui::settings::selectNetwork(ui::editableState().values, ssid.c_str())) {
        Serial.println("Wi-Fi profile selected; use wifi connect, then wifi save");
        writeResp(responseOut, responseSize, "Profile selected");
      } else {
        Serial.println("No profile slot available or invalid SSID");
        writeResp(responseOut, responseSize, "Select failed");
      }
      return true;
    }
    if (arg == "scan") {
      startWifiScan();
      Serial.println("Wi-Fi scan started");
      writeResp(responseOut, responseSize, "Wi-Fi scan started");
      return true;
    }
    if (arg == "connect") {
      const bool ok = wifiConnect(ui::state().values.wifi);
      const char* msg = ok ? "Wi-Fi connecting" : "Wi-Fi needs an SSID and credentials";
      Serial.println(msg);
      writeResp(responseOut, responseSize, msg);
      return true;
    }
    if (arg == "disconnect") {
      wifiDisconnect();
      writeResp(responseOut, responseSize, "Wi-Fi disconnected");
      Serial.println("Wi-Fi disconnected");
      return true;
    }
    if (arg == "list") {
      const WifiBook& book = ui::state().values.wifi;
      String out = "Saved Wi-Fi profiles:\n";
      if (book.count == 0) out += "  (none)\n";
      for (uint8_t i = 0; i < book.count; ++i) {
        out += i == book.active ? "  * " : "    ";
        out += book.list[i].ssid;
        out += '\n';
      }
      Serial.print(out);
      writeResp(responseOut, responseSize, out.c_str());
      return true;
    }
    if (arg == "forget") {
      const bool ok = ui::settings::forgetActive(ui::editableState().values);
      const char* msg = ok ? "Saved Wi-Fi profile forgotten" : "No profile to forget";
      Serial.println(msg);
      writeResp(responseOut, responseSize, msg);
      return true;
    }
    if (arg == "save") {
      const bool ok = ui::settings::save(ui::state().values);
      const char* msg = ok ? "Wi-Fi credentials saved" : "Failed to save settings";
      Serial.println(msg);
      writeResp(responseOut, responseSize, msg);
      return true;
    }

    struct Field {
      const char* name;
      char* target;
      size_t size;
    };
    ui::State& state = ui::editableState();
    WifiCredentials* profile = ui::settings::activeProfile(state.values);
    const Field fields[] = {
        {"ssid", profile->ssid, sizeof(profile->ssid)},
        {"pass", profile->password, sizeof(profile->password)},
        {"id", profile->identity, sizeof(profile->identity)},
        {"user", profile->username, sizeof(profile->username)},
    };
    for (const Field& field : fields) {
      const size_t nlen = strlen(field.name);
      if (arg.startsWith(String(field.name) + " ") && arg.length() > nlen + 1) {
        strncpy(field.target, arg.c_str() + nlen + 1, field.size - 1);
        field.target[field.size - 1] = '\0';
        Serial.printf("Wi-Fi %s set\n", field.name);
        writeResp(responseOut, responseSize, "Wi-Fi field updated");
        return true;
      }
    }
    const char* usage = "Usage: wifi [on|off|scan|connect|save|select|ssid|pass|id|user]";
    Serial.println(usage);
    writeResp(responseOut, responseSize, usage);
    return true;
  }
#endif

  return false;
}
