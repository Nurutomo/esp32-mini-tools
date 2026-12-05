#pragma once

#include <string>
#include <vector>
#include "fscript_vm.h"

// Pure C++ package metadata & path helpers (host-testable).
namespace app_pkg {

bool sanitizePackagePath(const std::string& filename, std::string& outPath);
bool isAllowedPackagePath(const std::string& path);
DynamicAppInfo parsePackageMetaFromText(const std::string& path, bool isLib, const std::string& text);

}  // namespace app_pkg

class AppManager {
public:
  std::vector<DynamicAppInfo> apps;
  std::vector<DynamicAppInfo> libs;

  void begin();
  void provisionBuiltInPackages(bool force = false);
  void scanPackages();
  bool importPackage(const std::string& filename, const std::string& content);
  std::string exportPackage(const std::string& path) const;
  bool deletePackage(const std::string& path);
  const DynamicAppInfo* findApp(const std::string& idOrTitle) const;
};

extern AppManager appMgr;
