#include "fscript_vm.h"
#include "system_config_model.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

#ifdef ARDUINO
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#if defined(USE_WIFI)
#include <WiFi.h>
#include "wifi_manager.h"
#endif
#include "display_hal.h"
#endif

FScriptVM appVM;

namespace {

std::string trimCopy(const std::string& s) {
  size_t b = 0;
  while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
  size_t e = s.size();
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
  return s.substr(b, e - b);
}

std::string toUpperCopy(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

bool startsWith(const std::string& s, const char* prefix) {
  const size_t n = strlen(prefix);
  return s.size() >= n && s.compare(0, n, prefix) == 0;
}

void tokenizeLine(const std::string& line, std::vector<std::string>& tok) {
  tok.clear();
  bool inQuote = false;
  bool hasToken = false;
  std::string current;
  for (char c : line) {
    if (c == '"') {
      inQuote = !inQuote;
      hasToken = true;
    } else if ((c == ' ' || c == '\t') && !inQuote) {
      if (hasToken) {
        tok.push_back(current);
        current.clear();
        hasToken = false;
      }
    } else {
      current += c;
      hasToken = true;
    }
  }
  if (hasToken) tok.push_back(current);
}

#ifdef ARDUINO
void k_print(const char* m) { Serial.println(m != nullptr ? m : ""); }
void k_draw_text(int x, int y, const char* t, bool i) { displayHal.drawText(x, y, t != nullptr ? t : "", i); }
void k_clear() { displayHal.clear(); }
void k_flush() { displayHal.flush(); }
void k_pin_mode(uint8_t p, uint8_t m) {
  if (isValidGpioPin(static_cast<int8_t>(p))) pinMode(p, m);
}
void k_digital_write(uint8_t p, uint8_t v) {
  if (isValidGpioPin(static_cast<int8_t>(p))) digitalWrite(p, v);
}
int k_digital_read(uint8_t p) {
  return isValidGpioPin(static_cast<int8_t>(p)) ? digitalRead(p) : 0;
}
uint32_t k_millis() { return millis(); }

KernelExportTable gKernelExports = {
  k_print, k_draw_text, k_clear, k_flush,
  k_pin_mode, k_digital_write, k_digital_read, k_millis
};

class ArduinoFScriptHost final : public FScriptHost {
public:
  void cls() override { displayHal.clear(); }
  void text(int x, int y, const std::string& msg, bool inv) override {
    displayHal.drawText(x, y, msg.c_str(), inv);
  }
  void rect(int x, int y, int w, int h, bool fill) override {
    displayHal.drawRect(x, y, w, h, fill, true);
  }
  void bar(int x, int y, int w, int h, int percent) override {
    displayHal.drawProgressBar(x, y, w, h, percent);
  }
  void flush() override { displayHal.flush(); }
  void pinModeOp(int pin, int mode) override {
    if (!isValidGpioPin(static_cast<int8_t>(pin))) return;
    pinMode(pin, mode == 1 ? OUTPUT : (mode == 2 ? INPUT_PULLUP : INPUT));
  }
  void digitalWriteOp(int pin, int val) override {
    if (!isValidGpioPin(static_cast<int8_t>(pin))) return;
    digitalWrite(pin, val ? HIGH : LOW);
  }
  int digitalReadOp(int pin) override {
    if (!isValidGpioPin(static_cast<int8_t>(pin))) return 0;
    return digitalRead(pin);
  }
  int analogReadOp(int pin) override {
    if (!isValidGpioPin(static_cast<int8_t>(pin))) return 0;
    return analogRead(pin);
  }
  void toneOp(int pin, int freq, int dur) override {
    if (!isValidGpioPin(static_cast<int8_t>(pin))) return;
    if (freq > 0) tone(pin, freq, dur);
    else noTone(pin);
  }
  uint32_t getHeapKb() override { return ESP.getFreeHeap() / 1024U; }
  uint32_t getUptimeSec() override { return millis() / 1000U; }
  int randomInt(int maxVal) override { return static_cast<int>(random(0, std::max(1, maxVal))); }
  int wifiScan(std::string* outSsids, int* outRssis, int maxCount) override {
#if defined(USE_WIFI)
    if (!isWifiActive()) return 0;
    const int n = WiFi.scanNetworks(false, true);
    const int count = std::max(0, std::min(n, maxCount));
    for (int i = 0; i < count; ++i) {
      outSsids[i] = WiFi.SSID(i).c_str();
      outRssis[i] = WiFi.RSSI(i);
    }
    return count;
#else
    (void)outSsids;
    (void)outRssis;
    (void)maxCount;
    return 0;
#endif
  }
  void print(const std::string& appName, const std::string& msg) override {
    if (Serial.availableForWrite() > 0) {
      Serial.printf("[APP:%s] %s\n", appName.c_str(), msg.c_str());
    }
  }
  bool readFileText(const std::string& path, std::string& outContent) override {
    if (!LittleFS.exists(path.c_str())) return false;
    File f = LittleFS.open(path.c_str(), "r");
    if (!f) return false;
    outContent.clear();
    outContent.reserve(f.size());
    while (f.available()) {
      outContent += static_cast<char>(f.read());
    }
    f.close();
    return true;
  }
};

ArduinoFScriptHost gArduinoHost;
#endif

}  // namespace

std::string FScriptVM::resolveVal(const std::string& token) const {
  if (!token.empty() && token[0] == '$') {
    const std::string key = token.substr(1);
    auto it = vars_.find(key);
    return it != vars_.end() ? it->second : "0";
  }
  return token;
}

int FScriptVM::resolveInt(const std::string& token) const {
  return std::atoi(resolveVal(token).c_str());
}

std::string FScriptVM::getVar(const std::string& name) const {
  auto it = vars_.find(name);
  return it != vars_.end() ? it->second : "";
}

bool FScriptVM::linkDynamicLibrary(const std::string& libName, FScriptHost& host) {
  const std::string path = "/libs/" + libName + ".flib";
  std::string content;
  if (!host.readFileText(path, content)) {
    host.print("VM-LINKER", "Missing dynamic library: " + path);
    return false;
  }

  std::istringstream iss(content);
  std::string rawLine;
  while (std::getline(iss, rawLine)) {
    const std::string line = trimCopy(rawLine);
    if (line.empty() || line[0] == '#' || startsWith(line, "//")) continue;
    if (startsWith(line, "NAME ") || startsWith(line, "AUTHOR ") || startsWith(line, "VERSION ")) continue;

    if (startsWith(line, "FUNC ")) {
      const std::string fnName = trimCopy(line.substr(5));
      const std::string fullFn = libName + "." + fnName;
      libFunctions_[fullFn] = static_cast<int>(lines_.size());
    } else if (line == "ENDFUNC") {
      lines_.push_back("RET");
    } else if (startsWith(line, "LABEL ")) {
      const std::string lbl = trimCopy(line.substr(6));
      labels_[lbl] = static_cast<int>(lines_.size());
      labels_[libName + "." + lbl] = static_cast<int>(lines_.size());
      lines_.push_back(line);
    } else {
      lines_.push_back(line);
    }
  }
  host.print("VM-LINKER", "Linked library: " + libName);
  return true;
}

void FScriptVM::executeBlock(int entryPc, FScriptHost& host, int maxSteps) {
  if (entryPc < 0 || entryPc >= static_cast<int>(lines_.size())) return;
  int cur = entryPc;
  std::vector<int> callStack;
  std::vector<std::string> tok;
  int steps = 0;

  while (cur < static_cast<int>(lines_.size()) && running_ && steps < maxSteps) {
    ++steps;
    const std::string& line = lines_[cur++];

    if (line == "END" || line == "ON_LOOP" || line == "ON_INPUT" || line == "ON_START") {
      break;
    }
    if (line == "RET") {
      if (callStack.empty()) break;
      cur = callStack.back();
      callStack.pop_back();
      continue;
    }

    tokenizeLine(line, tok);
    if (tok.empty()) continue;

    const std::string op = toUpperCopy(tok[0]);

    if (op == "SET" && tok.size() >= 3) {
      vars_[tok[1]] = resolveVal(tok[2]);
    } else if (op == "ADD" && tok.size() >= 3) {
      vars_[tok[1]] = std::to_string(resolveInt("$" + tok[1]) + resolveInt(tok[2]));
    } else if (op == "SUB" && tok.size() >= 3) {
      vars_[tok[1]] = std::to_string(resolveInt("$" + tok[1]) - resolveInt(tok[2]));
    } else if (op == "MUL" && tok.size() >= 3) {
      vars_[tok[1]] = std::to_string(resolveInt("$" + tok[1]) * resolveInt(tok[2]));
    } else if (op == "MOD" && tok.size() >= 3) {
      if (tok.size() >= 4) {
        const int a = resolveInt(tok[2]);
        const int d = resolveInt(tok[3]);
        vars_[tok[1]] = std::to_string(d != 0 ? (a % d) : 0);
      } else {
        const int d = resolveInt(tok[2]);
        vars_[tok[1]] = std::to_string(d != 0 ? (resolveInt("$" + tok[1]) % d) : 0);
      }
    } else if (op == "RAND" && tok.size() >= 3) {
      vars_[tok[1]] = std::to_string(host.randomInt(resolveInt(tok[2])));
    } else if (op == "CONCAT" && tok.size() >= 4) {
      vars_[tok[1]] = resolveVal(tok[2]) + resolveVal(tok[3]);
    } else if (op == "GOTO" && tok.size() >= 2) {
      auto it = labels_.find(tok[1]);
      if (it != labels_.end()) cur = it->second;
    } else if (op == "IF" && tok.size() >= 6 && toUpperCopy(tok[4]) == "GOTO") {
      const int a = resolveInt(tok[1]);
      const std::string& cmp = tok[2];
      const int b = resolveInt(tok[3]);
      bool cond = false;
      if (cmp == "==") cond = (a == b);
      else if (cmp == "!=") cond = (a != b);
      else if (cmp == "<") cond = (a < b);
      else if (cmp == ">") cond = (a > b);
      else if (cmp == "<=") cond = (a <= b);
      else if (cmp == ">=") cond = (a >= b);
      if (cond) {
        auto it = labels_.find(tok[5]);
        if (it != labels_.end()) cur = it->second;
      }
    } else if (op == "CALL" && tok.size() >= 2) {
      auto it = libFunctions_.find(tok[1]);
      if (it != libFunctions_.end()) {
        callStack.push_back(cur);
        cur = it->second;
      }
    } else if (op == "CLS") {
      host.cls();
    } else if (op == "TEXT" && tok.size() >= 4) {
      const int x = resolveInt(tok[1]);
      const int y = resolveInt(tok[2]);
      const std::string msg = resolveVal(tok[3]);
      const bool inv = (tok.size() >= 5 && resolveInt(tok[4]) != 0);
      host.text(x, y, msg, inv);
    } else if (op == "RECT" && tok.size() >= 5) {
      const bool fill = (tok.size() >= 6 && resolveInt(tok[5]) != 0);
      host.rect(resolveInt(tok[1]), resolveInt(tok[2]), resolveInt(tok[3]), resolveInt(tok[4]), fill);
    } else if (op == "BAR" && tok.size() >= 6) {
      host.bar(resolveInt(tok[1]), resolveInt(tok[2]), resolveInt(tok[3]), resolveInt(tok[4]), resolveInt(tok[5]));
    } else if (op == "FLUSH") {
      host.flush();
    } else if (op == "PINMODE" && tok.size() >= 3) {
      const int p = resolveInt(tok[1]);
      const std::string m = toUpperCopy(tok[2]);
      const int mode = (m == "OUTPUT") ? 1 : (m == "PULLUP" ? 2 : 0);
      host.pinModeOp(p, mode);
    } else if (op == "DWRITE" && tok.size() >= 3) {
      host.digitalWriteOp(resolveInt(tok[1]), resolveInt(tok[2]));
    } else if (op == "DREAD" && tok.size() >= 3) {
      vars_[tok[1]] = std::to_string(host.digitalReadOp(resolveInt(tok[2])));
    } else if (op == "AREAD" && tok.size() >= 3) {
      vars_[tok[1]] = std::to_string(host.analogReadOp(resolveInt(tok[2])));
    } else if (op == "TONE" && tok.size() >= 4) {
      host.toneOp(resolveInt(tok[1]), resolveInt(tok[2]), resolveInt(tok[3]));
    } else if (op == "GET_HEAP" && tok.size() >= 2) {
      vars_[tok[1]] = std::to_string(host.getHeapKb());
    } else if (op == "GET_UPTIME" && tok.size() >= 2) {
      vars_[tok[1]] = std::to_string(host.getUptimeSec());
    } else if (op == "WIFI_SCAN" && tok.size() >= 2) {
      std::string ssids[5];
      int rssis[5]{};
      const int n = host.wifiScan(ssids, rssis, 5);
      vars_[tok[1]] = std::to_string(n);
      for (int i = 0; i < n; ++i) {
        vars_["ssid_" + std::to_string(i)] = ssids[i];
        vars_["rssi_" + std::to_string(i)] = std::to_string(rssis[i]);
      }
    } else if (op == "PRINT" && tok.size() >= 2) {
      host.print(currentAppName_, resolveVal(tok[1]));
    } else if (op == "EXIT") {
      stop();
      break;
    }
  }
}

void FScriptVM::stop() {
  running_ = false;
  lines_.clear();
  labels_.clear();
  vars_.clear();
  libFunctions_.clear();
  startPc_ = -1;
  loopPc_ = -1;
  inputPc_ = -1;
#ifdef ARDUINO
  if (nativeExecMem_ != nullptr) {
    heap_caps_free(nativeExecMem_);
    nativeExecMem_ = nullptr;
  }
#endif
}

bool FScriptVM::launchScript(const std::string& appTitle, const std::string& scriptContent, FScriptHost& host) {
  stop();
  currentAppName_ = appTitle;

  std::vector<std::string> imports;
  std::vector<std::string> appRawLines;

  std::istringstream iss(scriptContent);
  std::string rawLine;
  while (std::getline(iss, rawLine)) {
    const std::string line = trimCopy(rawLine);
    if (line.empty() || line[0] == '#' || startsWith(line, "//")) continue;
    if (startsWith(line, "NAME ") || startsWith(line, "AUTHOR ") || startsWith(line, "VERSION ")) continue;

    if (startsWith(line, "IMPORT ")) {
      imports.push_back(trimCopy(line.substr(7)));
    } else {
      appRawLines.push_back(line);
    }
  }

  for (const std::string& lib : imports) {
    linkDynamicLibrary(lib, host);
  }

  for (const std::string& line : appRawLines) {
    if (startsWith(line, "LABEL ")) {
      labels_[trimCopy(line.substr(6))] = static_cast<int>(lines_.size());
    } else if (startsWith(line, "FUNC ")) {
      libFunctions_[trimCopy(line.substr(5))] = static_cast<int>(lines_.size());
    } else if (line == "ON_START") {
      startPc_ = static_cast<int>(lines_.size());
    } else if (line == "ON_LOOP") {
      loopPc_ = static_cast<int>(lines_.size());
    } else if (line == "ON_INPUT") {
      inputPc_ = static_cast<int>(lines_.size());
    }
    lines_.push_back(line == "ENDFUNC" ? "RET" : line);
  }

  running_ = true;
  vars_["KEY"] = "0";
  if (startPc_ >= 0) executeBlock(startPc_ + 1, host);
  host.flush();
  return true;
}

void FScriptVM::tick(InputEvent ev, FScriptHost& host) {
  if (!running_) return;
  if (ev == KEY_BACK) {
    stop();
    return;
  }
  if (ev != KEY_NONE && inputPc_ >= 0) {
    vars_["KEY"] = std::to_string(static_cast<int>(ev));
    executeBlock(inputPc_ + 1, host);
    host.flush();
  }
  if (loopPc_ >= 0) {
    executeBlock(loopPc_ + 1, host);
  }
}

#ifdef ARDUINO
bool FScriptVM::launchNativeBinary(const std::string& path, const std::string& appTitle) {
  stop();
  File f = LittleFS.open(path.c_str(), "r");
  if (!f) return false;
  const size_t sz = f.size();
  if (sz == 0 || sz > 16384) {
    f.close();
    return false;
  }

  nativeExecMem_ = heap_caps_malloc(sz, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT);
  if (nativeExecMem_ == nullptr) {
    f.close();
    return false;
  }

  f.read(static_cast<uint8_t*>(nativeExecMem_), sz);
  f.close();

  using NativeEntryFn = int (*)(KernelExportTable*);
  auto entry = reinterpret_cast<NativeEntryFn>(nativeExecMem_);
  Serial.printf("[KERNEL] Executing Native IRAM Binary: %s (%u bytes)\n",
                appTitle.c_str(), static_cast<unsigned>(sz));
  const int ret = entry(&gKernelExports);
  Serial.printf("[KERNEL] Native Binary returned: %d\n", ret);
  heap_caps_free(nativeExecMem_);
  nativeExecMem_ = nullptr;
  return true;
}

bool FScriptVM::launch(const DynamicAppInfo& app) {
  if (app.isNativeBin) {
    return launchNativeBinary(app.filename, app.title);
  }
  std::string content;
  if (!gArduinoHost.readFileText(app.filename, content)) return false;
  return launchScript(app.title, content, gArduinoHost);
}

void FScriptVM::tick(InputEvent ev) {
  tick(ev, gArduinoHost);
}
#endif
