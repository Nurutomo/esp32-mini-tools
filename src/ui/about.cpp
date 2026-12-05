#include "about.h"

#include "display_internal.h"
#include <stdio.h>

#ifndef FW_VERSION
#define FW_VERSION "unknown"
#endif

#ifndef FW_COMMIT
#define FW_COMMIT "unknown"
#endif

namespace ui {
namespace about {

void render() {
  char version[24];
  char commit[24];
  snprintf(version, sizeof(version), "Version: %.15s", FW_VERSION);
  snprintf(commit, sizeof(commit), "Commit: %.16s", FW_COMMIT);
  const char* lines[] = {
      "Author: Nurutomo",
      version,
      commit,
      "github.com/Nurutomo/",
  };
  display::textLines("About", lines, 4, "esp32-mini-tools");
}

}  // namespace about
}  // namespace ui
