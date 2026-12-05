#pragma once

#include <Preferences.h>
#include "config.h"
#include "system_config_model.h"

class ConfigManager {
public:
  SystemConfig cfg;
  Preferences prefs;

  void loadDefaults();
  void begin();
  void save();
  void resetDefaults();
};

extern ConfigManager sysConfig;
