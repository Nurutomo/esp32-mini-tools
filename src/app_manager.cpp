#include "app_manager.h"

#include <sstream>
#include "config.h"

#ifdef ARDUINO
#include <Arduino.h>
#include <LittleFS.h>
#endif

AppManager appMgr;

namespace {

std::string trimCopy(const std::string& s) {
  size_t b = 0;
  while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
  size_t e = s.size();
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
  return s.substr(b, e - b);
}

bool endsWith(const std::string& s, const char* suffix) {
  const size_t n = strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

bool startsWith(const std::string& s, const char* prefix) {
  const size_t n = strlen(prefix);
  return s.size() >= n && s.compare(0, n, prefix) == 0;
}

}  // namespace

namespace app_pkg {

bool isAllowedPackagePath(const std::string& path) {
  if (path.find("..") != std::string::npos) return false;
  return startsWith(path, "/apps/") || startsWith(path, "/libs/");
}

bool sanitizePackagePath(const std::string& filename, std::string& outPath) {
  std::string clean = trimCopy(filename);
  if (clean.empty() || clean.find("..") != std::string::npos) return false;

  if (clean[0] == '/') {
    if (!isAllowedPackagePath(clean)) return false;
    outPath = clean;
    return true;
  }

  // Strip any accidental subdirectories from bare filenames.
  const size_t slash = clean.find_last_of('/');
  if (slash != std::string::npos) clean = clean.substr(slash + 1);
  if (clean.empty()) return false;

  if (endsWith(clean, ".flib")) {
    outPath = "/libs/" + clean;
  } else if (endsWith(clean, ".fapp") || endsWith(clean, ".bin")) {
    outPath = "/apps/" + clean;
  } else {
    outPath = "/apps/" + clean + ".fapp";
  }
  return true;
}

DynamicAppInfo parsePackageMetaFromText(const std::string& path, bool isLib, const std::string& text) {
  DynamicAppInfo info;
  info.filename = path;
  info.isLibrary = isLib;
  info.isNativeBin = endsWith(path, ".bin");

  const size_t slash = path.find_last_of('/');
  const size_t dot = path.find_last_of('.');
  const size_t start = (slash == std::string::npos) ? 0 : slash + 1;
  const size_t end = (dot != std::string::npos && dot > start) ? dot : path.size();
  info.id = path.substr(start, end - start);
  info.title = info.id;
  info.author = "Unknown";
  info.version = "1.0";

  if (info.isNativeBin) {
    info.title = info.id + " [BIN]";
    return info;
  }

  std::istringstream iss(text);
  std::string line;
  for (int i = 0; i < 6 && std::getline(iss, line); ++i) {
    line = trimCopy(line);
    if (startsWith(line, "NAME ")) info.title = trimCopy(line.substr(5));
    else if (startsWith(line, "AUTHOR ")) info.author = trimCopy(line.substr(7));
    else if (startsWith(line, "VERSION ")) info.version = trimCopy(line.substr(8));
  }
  return info;
}

}  // namespace app_pkg

#ifdef ARDUINO
namespace {

DynamicAppInfo parsePackageFile(const std::string& path, bool isLib) {
  std::string head;
  if (!endsWith(path, ".bin")) {
    File f = LittleFS.open(path.c_str(), "r");
    if (f) {
      for (int i = 0; i < 6 && f.available(); ++i) {
        String l = f.readStringUntil('\n');
        head += l.c_str();
        head += '\n';
      }
      f.close();
    }
  }
  return app_pkg::parsePackageMetaFromText(path, isLib, head);
}

void writeFileIfMissingOrForced(const char* path, const char* content, bool force) {
  if (!force && LittleFS.exists(path)) return;
  File f = LittleFS.open(path, "w");
  if (f) {
    f.print(content);
    f.close();
  }
}

}  // namespace

void AppManager::begin() {
  if (!LittleFS.begin(true)) {
    Serial.println("[FS] LittleFS mount failed!");
    return;
  }
  if (!LittleFS.exists("/apps")) LittleFS.mkdir("/apps");
  if (!LittleFS.exists("/libs")) LittleFS.mkdir("/libs");

  if (!LittleFS.exists("/.provisioned")) {
    provisionBuiltInPackages(false);
    File marker = LittleFS.open("/.provisioned", "w");
    if (marker) {
      marker.print("1");
      marker.close();
    }
  }
  scanPackages();
}

void AppManager::provisionBuiltInPackages(bool force) {
  // Use board LED_PIN for hw_utils toggle demo and default buzzer pin (10 on C3, 15 on classic).
  char hwUtils[512];
  snprintf(hwUtils, sizeof(hwUtils),
    "NAME HW_Utils_Lib\n"
    "AUTHOR FlipperESP32\n"
    "VERSION 1.0\n"
    "FUNC toggle_led\n"
    "  PINMODE %d OUTPUT\n"
    "  DREAD cur_state %d\n"
    "  IF $cur_state == 0 GOTO led_on\n"
    "  DWRITE %d 0\n"
    "  SET led_status OFF\n"
    "  RET\n"
    "  LABEL led_on\n"
    "  DWRITE %d 1\n"
    "  SET led_status ON\n"
    "ENDFUNC\n"
    "FUNC beep_ok\n"
    "  TONE 15 2400 60\n"
    "ENDFUNC\n",
    LED_PIN, LED_PIN, LED_PIN, LED_PIN);
  writeFileIfMissingOrForced("/libs/hw_utils.flib", hwUtils, force);

  char gpioDemo[512];
  snprintf(gpioDemo, sizeof(gpioDemo),
    "NAME GPIO Controller\n"
    "AUTHOR CoreOS\n"
    "VERSION 1.2\n"
    "IMPORT hw_utils\n"
    "ON_START\n"
    "  SET led_status OFF\n"
    "  CLS\n"
    "  TEXT 0 0 \"[GPIO & LIB DEMO]\" 1\n"
    "  TEXT 0 16 \"OK: Toggle GPIO %d\"\n"
    "  TEXT 0 28 \"Status: OFF\"\n"
    "  TEXT 0 54 \"BACK: Exit\"\n"
    "  FLUSH\n"
    "END\n"
    "ON_INPUT\n"
    "  IF $KEY != 5 GOTO skip_toggle\n"
    "  CALL hw_utils.toggle_led\n"
    "  CALL hw_utils.beep_ok\n"
    "  CLS\n"
    "  TEXT 0 0 \"[GPIO & LIB DEMO]\" 1\n"
    "  TEXT 0 16 \"OK: Toggle GPIO %d\"\n"
    "  CONCAT msg \"Status: \" $led_status\n"
    "  TEXT 0 28 $msg\n"
    "  TEXT 0 54 \"BACK: Exit\"\n"
    "  FLUSH\n"
    "  LABEL skip_toggle\n"
    "END\n",
    LED_PIN, LED_PIN);
  writeFileIfMissingOrForced("/apps/gpio_ctrl.fapp", gpioDemo, force);

  writeFileIfMissingOrForced("/apps/wifi_scan.fapp",
    "NAME WiFi Analyzer\n"
    "AUTHOR NetTools\n"
    "VERSION 1.0\n"
    "ON_START\n"
    "  CLS\n"
    "  TEXT 0 0 \"[WIFI ANALYZER]\" 1\n"
    "  TEXT 0 20 \"Scanning AP...\"\n"
    "  FLUSH\n"
    "  WIFI_SCAN ap_cnt\n"
    "  CLS\n"
    "  TEXT 0 0 \"[WIFI ANALYZER]\" 1\n"
    "  CONCAT hdr \"Found AP: \" $ap_cnt\n"
    "  TEXT 0 12 $hdr\n"
    "  IF $ap_cnt == 0 GOTO no_ap\n"
    "  TEXT 0 24 $ssid_0\n"
    "  TEXT 0 34 $ssid_1\n"
    "  TEXT 0 44 $ssid_2\n"
    "  GOTO end_scan\n"
    "  LABEL no_ap\n"
    "  TEXT 0 26 \"WiFi OFF / 0 AP\"\n"
    "  LABEL end_scan\n"
    "  TEXT 0 54 \"OK:Rescan BACK:Exit\"\n"
    "  FLUSH\n"
    "END\n"
    "ON_INPUT\n"
    "  IF $KEY == 5 GOTO rescan\n"
    "  END\n"
    "  LABEL rescan\n"
    "  WIFI_SCAN ap_cnt\n"
    "  CLS\n"
    "  TEXT 0 0 \"[WIFI ANALYZER]\" 1\n"
    "  CONCAT hdr \"Found AP: \" $ap_cnt\n"
    "  TEXT 0 12 $hdr\n"
    "  TEXT 0 24 $ssid_0\n"
    "  TEXT 0 34 $ssid_1\n"
    "  TEXT 0 54 \"OK:Rescan BACK:Exit\"\n"
    "  FLUSH\n"
    "END\n", force);

  writeFileIfMissingOrForced("/apps/sys_mon.fapp",
    "NAME System Monitor\n"
    "AUTHOR Kernel\n"
    "VERSION 1.0\n"
    "ON_START\n"
    "  SET tick 0\n"
    "END\n"
    "ON_LOOP\n"
    "  ADD tick 1\n"
    "  MOD rem $tick 15\n"
    "  IF $rem != 1 GOTO skip_draw\n"
    "  GET_HEAP free_kb\n"
    "  GET_UPTIME up_sec\n"
    "  CLS\n"
    "  TEXT 0 0 \"[SYSTEM MONITOR]\" 1\n"
    "  CONCAT h_str \"Free RAM: \" $free_kb\n"
    "  CONCAT h_str $h_str \" KB\"\n"
    "  TEXT 0 16 $h_str\n"
    "  CONCAT u_str \"Uptime  : \" $up_sec\n"
    "  CONCAT u_str $u_str \" s\"\n"
    "  TEXT 0 28 $u_str\n"
    "  BAR 0 42 120 8 75\n"
    "  TEXT 0 54 \"BACK: Main Menu\"\n"
    "  FLUSH\n"
    "  LABEL skip_draw\n"
    "END\n", force);
}

void AppManager::scanPackages() {
  apps.clear();
  libs.clear();

  auto scanDir = [&](const char* dirPath, bool isLib, std::vector<DynamicAppInfo>& out) {
    File dir = LittleFS.open(dirPath);
    if (!dir || !dir.isDirectory()) return;
    File file = dir.openNextFile();
    while (file) {
      if (!file.isDirectory()) {
        std::string p = file.path();
        if (p.empty() || p[0] != '/') p = std::string(dirPath) + "/" + p;
        out.push_back(parsePackageFile(p, isLib));
      }
      file = dir.openNextFile();
    }
  };

  scanDir("/apps", false, apps);
  scanDir("/libs", true, libs);
}

bool AppManager::importPackage(const std::string& filename, const std::string& content) {
  std::string targetPath;
  if (!app_pkg::sanitizePackagePath(filename, targetPath)) return false;

  File f = LittleFS.open(targetPath.c_str(), "w");
  if (!f) return false;
  f.write(reinterpret_cast<const uint8_t*>(content.data()), content.size());
  f.close();
  scanPackages();
  return true;
}

std::string AppManager::exportPackage(const std::string& path) const {
  if (!app_pkg::isAllowedPackagePath(path) || !LittleFS.exists(path.c_str())) return "";
  File f = LittleFS.open(path.c_str(), "r");
  if (!f) return "";
  std::string content;
  content.reserve(f.size());
  while (f.available()) {
    content += static_cast<char>(f.read());
  }
  f.close();
  return content;
}

bool AppManager::deletePackage(const std::string& path) {
  if (!app_pkg::isAllowedPackagePath(path) || !LittleFS.exists(path.c_str())) return false;
  const bool ok = LittleFS.remove(path.c_str());
  scanPackages();
  return ok;
}

const DynamicAppInfo* AppManager::findApp(const std::string& idOrTitle) const {
  for (const auto& a : apps) {
    if (a.id == idOrTitle || a.title == idOrTitle) return &a;
  }
  return nullptr;
}
#endif
