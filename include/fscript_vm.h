#pragma once

#include <stdint.h>
#include <string>
#include <vector>
#include <map>
#include "input_manager.h"

// Export table passed to native IRAM binary modules (.bin).
struct KernelExportTable {
  void (*os_print)(const char* msg);
  void (*os_draw_text)(int x, int y, const char* text, bool inv);
  void (*os_clear)();
  void (*os_flush)();
  void (*os_pin_mode)(uint8_t pin, uint8_t mode);
  void (*os_digital_write)(uint8_t pin, uint8_t val);
  int  (*os_digital_read)(uint8_t pin);
  uint32_t (*os_millis)();
};

struct DynamicAppInfo {
  std::string id;       // Filename without extension
  std::string filename; // Full LittleFS path (/apps/xxx.fapp or /libs/xxx.flib)
  std::string title;
  std::string author;
  std::string version;
  bool isLibrary = false;
  bool isNativeBin = false;
};

// Host abstraction for FScriptVM (allows unit testing on host and execution on ESP32).
class FScriptHost {
public:
  virtual ~FScriptHost() {}
  virtual void cls() = 0;
  virtual void text(int x, int y, const std::string& msg, bool inv) = 0;
  virtual void rect(int x, int y, int w, int h, bool fill) = 0;
  virtual void bar(int x, int y, int w, int h, int percent) = 0;
  virtual void flush() = 0;
  virtual void pinModeOp(int pin, int mode) = 0; // 0=INPUT, 1=OUTPUT, 2=INPUT_PULLUP
  virtual void digitalWriteOp(int pin, int val) = 0;
  virtual int  digitalReadOp(int pin) = 0;
  virtual int  analogReadOp(int pin) = 0;
  virtual void toneOp(int pin, int freq, int dur) = 0;
  virtual uint32_t getHeapKb() = 0;
  virtual uint32_t getUptimeSec() = 0;
  virtual int  randomInt(int maxVal) = 0;
  virtual int  wifiScan(std::string* outSsids, int* outRssis, int maxCount) = 0;
  virtual void print(const std::string& appName, const std::string& msg) = 0;
  virtual bool readFileText(const std::string& path, std::string& outContent) = 0;
};

class FScriptVM {
private:
  std::vector<std::string> lines_;
  std::map<std::string, int> labels_;
  std::map<std::string, std::string> vars_;
  std::map<std::string, int> libFunctions_;
  int startPc_ = -1;
  int loopPc_ = -1;
  int inputPc_ = -1;
  bool running_ = false;
  std::string currentAppName_;
  void* nativeExecMem_ = nullptr;

  std::string resolveVal(const std::string& token) const;
  int resolveInt(const std::string& token) const;
  bool linkDynamicLibrary(const std::string& libName, FScriptHost& host);
  void executeBlock(int entryPc, FScriptHost& host, int maxSteps = 250);

public:
  bool isRunning() const { return running_; }
  const std::string& getCurrentApp() const { return currentAppName_; }
  std::string getVar(const std::string& name) const;

  void stop();
  bool launchScript(const std::string& appTitle, const std::string& scriptContent, FScriptHost& host);
  void tick(InputEvent ev, FScriptHost& host);

#ifdef ARDUINO
  bool launchNativeBinary(const std::string& path, const std::string& appTitle);
  bool launch(const DynamicAppInfo& app);
  void tick(InputEvent ev);
#endif
};

extern FScriptVM appVM;
