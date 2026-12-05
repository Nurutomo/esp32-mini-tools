#include "kernel_cli.h"

#include <Arduino.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <LittleFS.h>
#include <SPI.h>
#include <Wire.h>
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
      "wifi [on|off|scan|connect|disconnect|list|forget|save|select <ssid>|ssid|pass|id|user <val>]\n"
      "analog read <GPIO> | analog write <GPIO> <0..255>\n"
      "i2c read <addr> <count> | i2c write <addr> <hex bytes>\n"
      "spi <cs> <hex bytes> | uart <rx> <tx> <baud> <text>\n"
      "pwd | ls [path] | tree [path] | cat <path> | mkdir <path> | touch <path>\n"
      "rm <path> | mv <src> <dst> | cp <src> <dst> | fs get64 <path> | fs write64 <path>|<base64> | fs append64 <path>|<base64>\n";
  Serial.print(helpText);
  writeResp(out, outSize, helpText);
}

#if defined(ARDUINO)
bool isAllowedFsPath(const String& path, bool allowRoot = false) {
  if (path.indexOf("..") >= 0 || path.indexOf('\\') >= 0) return false;
  if (allowRoot && (path == "/" || path == "/apps" || path == "/libs")) return true;
  return path.startsWith("/apps/") || path.startsWith("/libs/");
}

bool parseHexBytes(const String& text, uint8_t* bytes, size_t capacity, size_t& count) {
  count = 0;
  const char* cursor = text.c_str();
  while (*cursor != '\0') {
    while (*cursor == ' ' || *cursor == '\t' || *cursor == ',' || *cursor == ':') ++cursor;
    if (*cursor == '\0') break;
    if (cursor[0] == '0' && (cursor[1] == 'x' || cursor[1] == 'X')) cursor += 2;
    char* end = nullptr;
    const long value = strtol(cursor, &end, 16);
    if (end == cursor || value < 0 || value > 255 || count >= capacity) return false;
    if (*end != '\0' && *end != ' ' && *end != '\t' && *end != ',' && *end != ':') return false;
    bytes[count++] = static_cast<uint8_t>(value);
    cursor = end;
  }
  return count > 0;
}

void appendHexResponse(char* out, size_t outSize, const uint8_t* bytes, size_t count) {
  if (out == nullptr || outSize == 0) return;
  size_t used = 0;
  for (size_t i = 0; i < count && used + 4 < outSize; ++i) {
    const int written = snprintf(out + used, outSize - used, "%s%02X",
                                 i == 0 ? "" : " ", bytes[i]);
    if (written <= 0) break;
    used += static_cast<size_t>(written);
  }
}

void listFsPath(const String& path, uint8_t depth, String& out, bool tree) {
  File dir = LittleFS.open(path.c_str(), "r");
  if (!dir || !dir.isDirectory() || depth > 8) return;
  File entry = dir.openNextFile();
  while (entry && out.length() < 768) {
    const String name = entry.name();
    String childPath = name.startsWith("/") ? name : path + "/" + name;
    for (uint8_t i = 0; i < depth; ++i) out += "  ";
    out += entry.isDirectory() ? "[D] " : "[F] ";
    out += name;
    if (!entry.isDirectory()) {
      out += " (";
      out += String(entry.size());
      out += " bytes)";
    }
    out += '\n';
    const bool isDirectory = entry.isDirectory();
    entry.close();
    if (tree && isDirectory) listFsPath(childPath, static_cast<uint8_t>(depth + 1), out, tree);
    entry = dir.openNextFile();
  }
  dir.close();
}

bool readFsFile(const String& path, String& contents) {
  if (!isAllowedFsPath(path)) return false;
  File file = LittleFS.open(path.c_str(), "r");
  if (!file || file.isDirectory() || file.size() > 8192) return false;
  contents.reserve(file.size());
  while (file.available()) contents += static_cast<char>(file.read());
  file.close();
  return true;
}

int8_t base64Value(char ch) {
  if (ch >= 'A' && ch <= 'Z') return static_cast<int8_t>(ch - 'A');
  if (ch >= 'a' && ch <= 'z') return static_cast<int8_t>(ch - 'a' + 26);
  if (ch >= '0' && ch <= '9') return static_cast<int8_t>(ch - '0' + 52);
  if (ch == '+') return 62;
  if (ch == '/') return 63;
  return -1;
}

bool decodeBase64(const String& text, uint8_t* out, size_t capacity, size_t& count) {
  count = 0;
  const size_t length = text.length();
  if (length == 0 || (length % 4) != 0) return false;
  for (size_t i = 0; i < length; i += 4) {
    const int8_t a = base64Value(text[i]);
    const int8_t b = base64Value(text[i + 1]);
    const bool padC = text[i + 2] == '=';
    const bool padD = text[i + 3] == '=';
    const int8_t c = padC ? 0 : base64Value(text[i + 2]);
    const int8_t d = padD ? 0 : base64Value(text[i + 3]);
    if (a < 0 || b < 0 || c < 0 || d < 0 ||
        (padC && !padD) || (i + 4 != length && (padC || padD))) return false;
    if (count >= capacity) return false;
    out[count++] = static_cast<uint8_t>((a << 2) | (b >> 4));
    if (!padC) {
      if (count >= capacity) return false;
      out[count++] = static_cast<uint8_t>((b << 4) | (c >> 2));
    }
    if (!padD) {
      if (count >= capacity) return false;
      out[count++] = static_cast<uint8_t>((c << 6) | d);
    }
  }
  return true;
}

void appendBase64(String& out, const uint8_t* bytes, size_t count) {
  static constexpr char alphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  for (size_t i = 0; i < count; i += 3) {
    const uint32_t value = (static_cast<uint32_t>(bytes[i]) << 16) |
                           (i + 1 < count ? static_cast<uint32_t>(bytes[i + 1]) << 8 : 0) |
                           (i + 2 < count ? bytes[i + 2] : 0);
    out += alphabet[(value >> 18) & 0x3F];
    out += alphabet[(value >> 12) & 0x3F];
    out += i + 1 < count ? alphabet[(value >> 6) & 0x3F] : '=';
    out += i + 2 < count ? alphabet[value & 0x3F] : '=';
  }
}
#endif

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

  if (cmd.startsWith("analog read ")) {
    char* end = nullptr;
    const long pin = strtol(cmd.c_str() + 12, &end, 10);
    if (end == cmd.c_str() + 12 || *end != '\0' || !isAdcCapablePin(pin)) {
      writeResp(responseOut, responseSize, "Usage: analog read <ADC-capable GPIO>");
      return true;
    }
    pinMode(static_cast<uint8_t>(pin), INPUT);
    char result[48];
    snprintf(result, sizeof(result), "GPIO %ld: %d", pin, analogRead(static_cast<uint8_t>(pin)));
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("analog write ")) {
    long pin = -1;
    long value = -1;
    char extra = '\0';
    if (sscanf(cmd.c_str() + 13, "%ld %ld %c", &pin, &value, &extra) != 2 ||
        !isValidOutputPin(pin) || value < 0 || value > 255) {
      writeResp(responseOut, responseSize, "Usage: analog write <GPIO> <0..255>");
      return true;
    }
    pinMode(static_cast<uint8_t>(pin), OUTPUT);
    analogWrite(static_cast<uint8_t>(pin), static_cast<uint8_t>(value));
    char result[48];
    snprintf(result, sizeof(result), "GPIO %ld PWM set to %ld", pin, value);
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("i2c read ")) {
    long address = -1;
    long count = 0;
    char extra = '\0';
    if (sscanf(cmd.c_str() + 9, "%li %ld %c", &address, &count, &extra) != 2 ||
        address < 0x03 || address > 0x77 || count < 1 || count > 32 ||
        !isValidOutputPin(sysConfig.cfg.i2cSda) ||
        !isValidOutputPin(sysConfig.cfg.i2cScl) ||
        sysConfig.cfg.i2cSda == sysConfig.cfg.i2cScl ||
        !Wire.begin(sysConfig.cfg.i2cSda, sysConfig.cfg.i2cScl)) {
      writeResp(responseOut, responseSize, "Usage: i2c read <addr> <count 1..32>");
      return true;
    }
    Wire.setClock(100000);
    uint8_t data[32]{};
    const uint8_t received = Wire.requestFrom(static_cast<uint8_t>(address),
                                               static_cast<uint8_t>(count));
    size_t readCount = 0;
    while (Wire.available() && readCount < sizeof(data)) {
      data[readCount++] = static_cast<uint8_t>(Wire.read());
    }
    char result[128];
    appendHexResponse(result, sizeof(result), data, readCount);
    if (readCount == 0) snprintf(result, sizeof(result), "I2C read returned no data");
    Serial.printf("I2C 0x%02lX read %u/%ld bytes: %s\n", address,
                  static_cast<unsigned>(received), count, result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("i2c write ")) {
    const char* args = cmd.c_str() + 10;
    char* end = nullptr;
    const long address = strtol(args, &end, 0);
    uint8_t data[32]{};
    size_t count = 0;
    if (end == args || address < 0x03 || address > 0x77 ||
        !parseHexBytes(String(end), data, sizeof(data), count) ||
        !isValidOutputPin(sysConfig.cfg.i2cSda) ||
        !isValidOutputPin(sysConfig.cfg.i2cScl) ||
        sysConfig.cfg.i2cSda == sysConfig.cfg.i2cScl ||
        !Wire.begin(sysConfig.cfg.i2cSda, sysConfig.cfg.i2cScl)) {
      writeResp(responseOut, responseSize, "Usage: i2c write <addr> <hex bytes>");
      return true;
    }
    Wire.setClock(100000);
    Wire.beginTransmission(static_cast<uint8_t>(address));
    const size_t written = Wire.write(data, count);
    const uint8_t error = Wire.endTransmission();
    char result[48];
    snprintf(result, sizeof(result), error == 0 && written == count
                                          ? "I2C write OK (%u bytes)"
                                          : "I2C write failed (%u)",
             static_cast<unsigned>(error == 0 ? written : error));
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("spi ")) {
    const char* args = cmd.c_str() + 4;
    char* end = nullptr;
    const long cs = strtol(args, &end, 10);
    uint8_t data[32]{};
    size_t count = 0;
    if (end == args || !isValidOutputPin(cs) ||
        !parseHexBytes(String(end), data, sizeof(data), count) ||
        !isValidOutputPin(sysConfig.cfg.spiMosi) ||
        !isValidOutputPin(sysConfig.cfg.spiSclk)) {
      writeResp(responseOut, responseSize, "Usage: spi <cs GPIO> <hex bytes>");
      return true;
    }
    SPI.begin(sysConfig.cfg.spiSclk, sysConfig.cfg.spiMiso,
              sysConfig.cfg.spiMosi, static_cast<int8_t>(cs));
    pinMode(static_cast<uint8_t>(cs), OUTPUT);
    SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
    digitalWrite(static_cast<uint8_t>(cs), LOW);
    for (size_t i = 0; i < count; ++i) data[i] = SPI.transfer(data[i]);
    digitalWrite(static_cast<uint8_t>(cs), HIGH);
    SPI.endTransaction();
    char result[128];
    appendHexResponse(result, sizeof(result), data, count);
    Serial.printf("SPI RX: %s\n", result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("uart ")) {
    String args = cmd.substring(5);
    const int first = args.indexOf(' ');
    const int second = first < 0 ? -1 : args.indexOf(' ', first + 1);
    const int third = second < 0 ? -1 : args.indexOf(' ', second + 1);
    if (first < 1 || second < 0 || third < 0) {
      writeResp(responseOut, responseSize, "Usage: uart <rx GPIO|-1> <tx GPIO> <baud> <text>");
      return true;
    }
    const long rx = args.substring(0, first).toInt();
    const long tx = args.substring(first + 1, second).toInt();
    const long baud = args.substring(second + 1, third).toInt();
    const String payload = args.substring(third + 1);
    if ((rx != -1 && !isValidOutputPin(rx)) || !isValidOutputPin(tx) ||
        baud < 300 || baud > 2000000 || payload.isEmpty()) {
      writeResp(responseOut, responseSize, "Invalid UART pins, baud rate, or payload");
      return true;
    }
    Serial1.end();
    Serial1.begin(static_cast<uint32_t>(baud), SERIAL_8N1,
                  static_cast<int8_t>(rx), static_cast<int8_t>(tx));
    Serial1.write(reinterpret_cast<const uint8_t*>(payload.c_str()), payload.length());
    Serial1.flush();
    delay(20);
    uint8_t received[32]{};
    size_t count = 0;
    while (Serial1.available() && count < sizeof(received)) {
      received[count++] = static_cast<uint8_t>(Serial1.read());
    }
    char result[128];
    if (count == 0) snprintf(result, sizeof(result), "UART sent %u bytes; no reply",
                             static_cast<unsigned>(payload.length()));
    else appendHexResponse(result, sizeof(result), received, count);
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

#if defined(ARDUINO)
  if (cmd == "pwd") {
    writeResp(responseOut, responseSize, "/");
    Serial.println("/");
    return true;
  }

  if (cmd == "ls" || cmd.startsWith("ls ") || cmd == "tree" || cmd.startsWith("tree ")) {
    const bool tree = cmd == "tree" || cmd.startsWith("tree ");
    String path = cmd.length() > (tree ? 4 : 3) ? cmd.substring(tree ? 5 : 3) : "/";
    path.trim();
    if (path.isEmpty()) path = "/";
    if (!isAllowedFsPath(path, true)) {
      writeResp(responseOut, responseSize, "Path must be /, /apps, or /libs");
      return true;
    }
    String result = tree ? "FS_TREE_BEGIN\n" : "";
    listFsPath(path, 0, result, tree);
    if (result.isEmpty()) result = "(empty)\n";
    if (tree) result += "FS_TREE_END\n";
    Serial.print(result);
    writeResp(responseOut, responseSize, result.c_str());
    return true;
  }

  if (cmd.startsWith("fs get64 ")) {
    String path = cmd.substring(9);
    path.trim();
    if (!isAllowedFsPath(path)) {
      const char* error = "FS64_ERROR:Path must be under /apps or /libs";
      Serial.println(error);
      writeResp(responseOut, responseSize, error);
      return true;
    }
    File file = LittleFS.open(path.c_str(), "r");
    if (!file || file.isDirectory() || file.size() > 2048) {
      if (file) file.close();
      const char* error = "FS64_ERROR:File missing or exceeds 2048-byte transfer limit";
      Serial.println(error);
      writeResp(responseOut, responseSize, error);
      return true;
    }
    const size_t size = file.size();
    uint8_t bytes[2048];
    size_t readCount = 0;
    while (file.available() && readCount < size) {
      bytes[readCount++] = static_cast<uint8_t>(file.read());
    }
    file.close();
    String result;
    result.reserve(2800);
    result += "FS64_BEGIN:";
    result += path;
    result += '\n';
    appendBase64(result, bytes, readCount);
    result += "\nFS64_END\n";
    Serial.print(result);
    writeResp(responseOut, responseSize, result.c_str());
    return true;
  }

  if (cmd.startsWith("cat ")) {
    String path = cmd.substring(4);
    path.trim();
    String contents;
    if (!readFsFile(path, contents)) {
      writeResp(responseOut, responseSize, "File not found or path is outside /apps and /libs");
    } else {
      Serial.print(contents);
      writeResp(responseOut, responseSize, contents.c_str());
    }
    return true;
  }

  if (cmd.startsWith("mkdir ")) {
    String path = cmd.substring(6);
    path.trim();
    const bool ok = isAllowedFsPath(path) && LittleFS.mkdir(path.c_str());
    const char* result = ok ? "Directory created" : "mkdir failed";
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("touch ")) {
    String path = cmd.substring(6);
    path.trim();
    bool ok = isAllowedFsPath(path);
    if (ok && !LittleFS.exists(path.c_str())) {
      File file = LittleFS.open(path.c_str(), "w");
      ok = static_cast<bool>(file);
      if (file) file.close();
    }
    const char* result = ok ? "File ready" : "touch failed";
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("rm ")) {
    String path = cmd.substring(3);
    path.trim();
    bool ok = isAllowedFsPath(path);
    if (ok && LittleFS.exists(path.c_str())) {
      File file = LittleFS.open(path.c_str(), "r");
      const bool directory = file && file.isDirectory();
      if (file) file.close();
      ok = directory ? LittleFS.rmdir(path.c_str()) : LittleFS.remove(path.c_str());
    } else {
      ok = false;
    }
    const char* result = ok ? "Removed" : "rm failed";
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("mv ") || cmd.startsWith("cp ")) {
    const bool move = cmd.startsWith("mv ");
    const int split = cmd.indexOf(' ', 3);
    if (split < 4) {
      writeResp(responseOut, responseSize, move ? "Usage: mv <src> <dst>" : "Usage: cp <src> <dst>");
      return true;
    }
    String source = cmd.substring(3, split);
    String target = cmd.substring(split + 1);
    source.trim();
    target.trim();
    bool ok = isAllowedFsPath(source) && isAllowedFsPath(target) &&
              LittleFS.exists(source.c_str());
    if (ok && move) {
      ok = LittleFS.rename(source.c_str(), target.c_str());
    } else if (ok) {
      String contents;
      ok = readFsFile(source, contents);
      if (ok) {
        File file = LittleFS.open(target.c_str(), "w");
        ok = static_cast<bool>(file) && file.write(
            reinterpret_cast<const uint8_t*>(contents.c_str()), contents.length()) ==
            contents.length();
        if (file) file.close();
      }
    }
    const char* result = ok ? (move ? "Moved" : "Copied") : "Operation failed";
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }

  if (cmd.startsWith("fs write64 ") || cmd.startsWith("fs append64 ") ||
      cmd.startsWith("fs write ") || cmd.startsWith("fs append ")) {
    const bool append = cmd.startsWith("fs append");
    const bool encoded = cmd.startsWith("fs write64 ") || cmd.startsWith("fs append64 ");
    const size_t prefixSize = encoded ? (append ? 12 : 11) : (append ? 10 : 9);
    const int separator = cmd.indexOf('|', static_cast<unsigned int>(prefixSize));
    if (separator < 0) {
      writeResp(responseOut, responseSize, append
          ? "Usage: fs append64 <path>|<base64>" : "Usage: fs write64 <path>|<base64>");
      return true;
    }
    String path = cmd.substring(prefixSize, separator);
    String contents = cmd.substring(separator + 1);
    path.trim();
    if (!isAllowedFsPath(path)) {
      writeResp(responseOut, responseSize, "Path must be under /apps or /libs");
      return true;
    }
    uint8_t decoded[300];
    size_t decodedSize = 0;
    if (encoded && !decodeBase64(contents, decoded, sizeof(decoded), decodedSize)) {
      writeResp(responseOut, responseSize, "Invalid or oversized base64 data");
      return true;
    }
    if (!encoded) contents.replace("\\n", "\n");
    File file = LittleFS.open(path.c_str(), append ? "a" : "w");
    const size_t bytesToWrite = encoded ? decodedSize : contents.length();
    const uint8_t* bytes = encoded ? decoded
                                   : reinterpret_cast<const uint8_t*>(contents.c_str());
    const bool ok = file && file.write(bytes, bytesToWrite) == bytesToWrite;
    if (file) file.close();
    if (ok) appMgr.scanPackages();
    const char* result = ok ? "File written" : "Write failed";
    Serial.println(result);
    writeResp(responseOut, responseSize, result);
    return true;
  }
#endif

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
      bool ok = ui::settings::forgetActive(ui::editableState().values);
      if (ok) {
        wifiDisconnect();
        ok = ui::settings::save(ui::state().values);
      }
      const char* msg = ok ? "Saved Wi-Fi profile forgotten" : "Forget failed";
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
    const char* usage = "Usage: wifi [on|off|scan|connect|disconnect|list|forget|save|select|ssid|pass|id|user]";
    Serial.println(usage);
    writeResp(responseOut, responseSize, usage);
    return true;
  }
#endif

  return false;
}
