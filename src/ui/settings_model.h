/**
 * @file settings_model.h
 * @brief UI settings data model (keyboard layouts, menu states, etc.)
 */

#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace ui {

/// Keyboard layout definitions and page handling.
/// The built-in layouts are 4 pages each of characters.
/// The host might define its own keyboard layout; we keep the built-in as fallback.

inline const char* pageChars(uint8_t page) {
  static constexpr const char* kPages[] = {
      "1234567890qwertyuiopasdfghjklz",
      "xcvbnmQWERTYUIOPASDFGHJKLZXCVB",
      "NM!\"#$%&'()*+,-./:;<=>?@[]^_{}",
      "\\|`~",
  };
  return kPages[page < 4 ? page : 0];
}

inline uint8_t pageCharCount(uint8_t page) {
  return static_cast<uint8_t>(strlen(pageChars(page)));
}

inline uint8_t pageCount() { return 4; }

inline const char* pageLabel(uint8_t page) {
  static constexpr const char* kLabels[] = {"1-z", "x-V", "N#", "#4"};
  return kLabels[page < 4 ? page : 0];
}

// ... other declarations ...

} // namespace ui