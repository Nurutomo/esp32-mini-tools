#include "about.h"

#include "display_internal.h"

namespace ui {
namespace about {

void render() {
  display::text("About", "FlipperESP32 MiniOS");
}

}  // namespace about
}  // namespace ui
