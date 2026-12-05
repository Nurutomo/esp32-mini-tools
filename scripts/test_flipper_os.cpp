// Host-side unit tests for FlipperESP32 OS modules (config, input, display HAL, package meta, FScriptVM).
// Build: g++ -std=c++17 -Wall -Wextra -Werror -Iinclude scripts/test_flipper_os.cpp src/display/display_hal.cpp src/fscript_vm.cpp src/app_manager.cpp -o /tmp/t_os && /tmp/t_os
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>

#include "app_manager.h"
#include "display_hal.h"
#include "fscript_vm.h"
#include "input_manager.h"
#include "system_config_model.h"

namespace {

class MockRasterDisplay final : public RasterDisplayBase {
public:
  bool pixels[64][128]{};
  int flushed = 0;

  bool init(const SystemConfig&) override { return true; }
  void clear() override { memset(pixels, 0, sizeof(pixels)); }
  void drawPixel(int x, int y, bool color) override {
    if (x >= 0 && x < 128 && y >= 0 && y < 64) {
      pixels[y][x] = color;
    }
  }
  void setInverted(bool) override {}
  void flush() override { ++flushed; }
  bool isReady() const override { return true; }
  const char* driverName() const override { return "MOCK_RASTER"; }
};

class MockFScriptHost final : public FScriptHost {
public:
  std::map<std::string, std::string> files;
  std::vector<std::string> displayLog;
  std::map<int, int> pinModes;
  std::map<int, int> pinValues;
  int lastTonePin = -1;
  int lastToneFreq = 0;
  int flushCount = 0;
  std::vector<std::string> printed;

  void cls() override { displayLog.clear(); }
  void text(int x, int y, const std::string& msg, bool inv) override {
    displayLog.push_back("TEXT(" + std::to_string(x) + "," + std::to_string(y) + "," + msg +
                           (inv ? ",1)" : ",0)"));
  }
  void rect(int x, int y, int w, int h, bool fill) override {
    displayLog.push_back("RECT(" + std::to_string(x) + "," + std::to_string(y) + "," +
                           std::to_string(w) + "," + std::to_string(h) + (fill ? ",1)" : ",0)"));
  }
  void bar(int x, int y, int w, int h, int percent) override {
    displayLog.push_back("BAR(" + std::to_string(x) + "," + std::to_string(y) + "," +
                           std::to_string(w) + "," + std::to_string(h) + "," +
                           std::to_string(percent) + ")");
  }
  void flush() override { ++flushCount; }
  void pinModeOp(int pin, int mode) override { pinModes[pin] = mode; }
  void digitalWriteOp(int pin, int val) override { pinValues[pin] = val ? 1 : 0; }
  int digitalReadOp(int pin) override {
    auto it = pinValues.find(pin);
    return it != pinValues.end() ? it->second : 0;
  }
  int analogReadOp(int pin) override { return 1000 + pin; }
  void toneOp(int pin, int freq, int dur) override {
    (void)dur;
    lastTonePin = pin;
    lastToneFreq = freq;
  }
  uint32_t getHeapKb() override { return 180; }
  uint32_t getUptimeSec() override { return 42; }
  int randomInt(int maxVal) override { return maxVal > 1 ? 3 % maxVal : 0; }
  int wifiScan(std::string* outSsids, int* outRssis, int maxCount) override {
    if (maxCount >= 2) {
      outSsids[0] = "TestNet";
      outRssis[0] = -45;
      outSsids[1] = "GuestWiFi";
      outRssis[1] = -72;
      return 2;
    }
    return 0;
  }
  void print(const std::string& appName, const std::string& msg) override {
    printed.push_back(appName + ":" + msg);
  }
  bool readFileText(const std::string& path, std::string& outContent) override {
    auto it = files.find(path);
    if (it == files.end()) return false;
    outContent = it->second;
    return true;
  }
};

void testSystemConfig() {
  SystemConfig cfg;
  loadDefaultSystemConfig(cfg);
  assert(cfg.displayType == DISP_OLED_SSD1306);
  assert(isValidGpioPin(cfg.i2cSda));
  assert(isValidGpioPin(cfg.i2cScl));
  assert(cfg.apSsid[0] != '\0');

  cfg.displayType = 99;
  cfg.lcdCols = 2;
  cfg.lcdRows = 99;
  cfg.btnUp = 120;
  cfg.btnDown = -5;
  cfg.apSsid[0] = '\0';
  sanitizeSystemConfig(cfg);
  assert(cfg.displayType == DISP_OLED_SSD1306);
  assert(cfg.lcdCols == 8);
  assert(cfg.lcdRows == 4);
  assert(cfg.btnUp == maxBoardGpio());
  assert(cfg.btnDown == -1);
  assert(strcmp(cfg.apSsid, "FlipperESP32-OS") == 0);
}

void testInputQueue() {
  InputQueue q;
  assert(q.pop() == KEY_NONE);
  assert(!q.push(KEY_NONE));
  for (int i = 0; i < 8; ++i) {
    assert(q.push(static_cast<InputEvent>((i % 6) + 1)));
  }
  assert(!q.push(KEY_OK));  // full
  assert(q.size() == 8);
  assert(q.pop() == KEY_UP);
  assert(q.pop() == KEY_DOWN);
  assert(q.push(KEY_BACK));
  assert(q.size() == 7);
  q.clear();
  assert(q.size() == 0);
  assert(q.pop() == KEY_NONE);
}

void testDisplayHalAndRaster() {
  SystemConfig cfg;
  loadDefaultSystemConfig(cfg);
  cfg.displayType = DISP_NONE;

  DisplayHAL hal;
  hal.applyConfig(cfg);
  assert(hal.hasActiveOutput());
  assert(!hal.isHardwareReady());
  assert(strcmp(hal.getActiveName(), "HEADLESS") == 0);

  hal.clear();
  hal.drawText(0, 0, "FlipperOS", true);
  hal.drawText(2, 16, "Item 1", false);
  hal.drawProgressBar(0, 32, 100, 8, 50);
  char mirror[256];
  hal.getMirrorText(mirror, sizeof(mirror));
  assert(strstr(mirror, ">FlipperOS\n") != nullptr);
  assert(strstr(mirror, " Item 1\n") != nullptr);
  assert(strstr(mirror, "[BAR 50%]") != nullptr);

  MockRasterDisplay raster;
  raster.clear();
  raster.drawText(2, 2, "AB", true);
  assert(raster.pixels[1][1] == true);   // inverted padding box
  assert(raster.pixels[2][2] == true);   // 'A' top-left pixel is empty -> bg (true)
  assert(raster.pixels[3][2] == false);  // 'A' left stem pixel is set -> fg (false)
  raster.drawRoundRect(10, 20, 30, 14, 3, false, true);
  assert(raster.pixels[20][15] == true);
  raster.fillTriangle(60, 10, 50, 25, 70, 25, true);
  assert(raster.pixels[20][60] == true);
  raster.drawProgressBar(0, 50, 50, 10, 80);
  assert(raster.pixels[54][10] == true);
}

void testPackageMetaAndPaths() {
  std::string out;
  assert(app_pkg::sanitizePackagePath("demo.fapp", out) && out == "/apps/demo.fapp");
  assert(app_pkg::sanitizePackagePath("utils.flib", out) && out == "/libs/utils.flib");
  assert(app_pkg::sanitizePackagePath("native.bin", out) && out == "/apps/native.bin");
  assert(app_pkg::sanitizePackagePath("plain", out) && out == "/apps/plain.fapp");
  assert(!app_pkg::sanitizePackagePath("../evil.fapp", out));
  assert(!app_pkg::sanitizePackagePath("/etc/passwd", out));
  assert(!app_pkg::sanitizePackagePath("", out));

  const std::string fapp =
      "NAME GPIO Controller\n"
      "AUTHOR CoreOS\n"
      "VERSION 1.2\n"
      "ON_START\n";
  DynamicAppInfo info = app_pkg::parsePackageMetaFromText("/apps/gpio_ctrl.fapp", false, fapp);
  assert(info.id == "gpio_ctrl");
  assert(info.title == "GPIO Controller");
  assert(info.author == "CoreOS");
  assert(info.version == "1.2");
  assert(!info.isLibrary && !info.isNativeBin);

  DynamicAppInfo binInfo = app_pkg::parsePackageMetaFromText("/apps/blink.bin", false, "");
  assert(binInfo.isNativeBin);
  assert(binInfo.title == "blink [BIN]");
}

void testFScriptVmAndDynamicLibrary() {
  MockFScriptHost host;
  host.files["/libs/hw_utils.flib"] =
      "NAME HW_Utils_Lib\n"
      "AUTHOR Test\n"
      "VERSION 1.0\n"
      "FUNC toggle_led\n"
      "  PINMODE 2 OUTPUT\n"
      "  DREAD cur_state 2\n"
      "  IF $cur_state == 0 GOTO led_on\n"
      "  DWRITE 2 0\n"
      "  SET led_status OFF\n"
      "  RET\n"
      "  LABEL led_on\n"
      "  DWRITE 2 1\n"
      "  SET led_status ON\n"
      "ENDFUNC\n"
      "FUNC beep_ok\n"
      "  TONE 15 2400 60\n"
      "ENDFUNC\n";

  const std::string appScript =
      "NAME GPIO Demo\n"
      "IMPORT hw_utils\n"
      "ON_START\n"
      "  SET counter 10\n"
      "  ADD counter 5\n"
      "  SUB counter 3\n"
      "  MUL counter 2\n"
      "  MOD rem $counter 7\n"
      "  MOD zero_safe $counter 0\n"
      "  SET m3 17\n"
      "  MOD m3 5\n"
      "  GET_HEAP heap_kb\n"
      "  GET_UPTIME up_s\n"
      "  WIFI_SCAN ap_cnt\n"
      "  CLS\n"
      "  TEXT 0 0 \"READY\" 1\n"
      "  FLUSH\n"
      "END\n"
      "ON_INPUT\n"
      "  IF $KEY != 5 GOTO skip_toggle\n"
      "  CALL hw_utils.toggle_led\n"
      "  CALL hw_utils.beep_ok\n"
      "  CONCAT status \"LED:\" $led_status\n"
      "  PRINT $status\n"
      "  LABEL skip_toggle\n"
      "END\n"
      "ON_LOOP\n"
      "  ADD ticks 1\n"
      "END\n";

  FScriptVM vm;
  assert(vm.launchScript("GPIO Demo", appScript, host));
  assert(vm.isRunning());
  assert(vm.getVar("counter") == "24");
  assert(vm.getVar("rem") == "3");
  assert(vm.getVar("zero_safe") == "0");
  assert(vm.getVar("m3") == "2");
  assert(vm.getVar("heap_kb") == "180");
  assert(vm.getVar("up_s") == "42");
  assert(vm.getVar("ap_cnt") == "2");
  assert(vm.getVar("ssid_0") == "TestNet");
  assert(!host.displayLog.empty());
  assert(host.displayLog[0] == "TEXT(0,0,READY,1)");
  assert(host.flushCount == 2);

  // Press OK (5) -> toggles GPIO 2 ON via dynamic library function with internal LABEL/GOTO!
  vm.tick(KEY_OK, host);
  assert(host.pinModes[2] == 1);
  assert(host.pinValues[2] == 1);
  assert(vm.getVar("led_status") == "ON");
  assert(host.lastTonePin == 15 && host.lastToneFreq == 2400);
  assert(vm.getVar("ticks") == "1");
  assert(!host.printed.empty() && host.printed.back() == "GPIO Demo:LED:ON");

  // Press OK again -> toggles GPIO 2 OFF!
  vm.tick(KEY_OK, host);
  assert(host.pinValues[2] == 0);
  assert(vm.getVar("led_status") == "OFF");
  assert(vm.getVar("ticks") == "2");

  // Press BACK -> stops VM cleanly
  vm.tick(KEY_BACK, host);
  assert(!vm.isRunning());
}

}  // namespace

int main() {
  testSystemConfig();
  testInputQueue();
  testDisplayHalAndRaster();
  testPackageMetaAndPaths();
  testFScriptVmAndDynamicLibrary();
  printf("FlipperESP32 OS host tests OK!\n");
  return 0;
}
