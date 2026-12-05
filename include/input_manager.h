#pragma once

#include <stdint.h>
#include "system_config_model.h"

enum InputEvent : uint8_t {
  KEY_NONE = 0,
  KEY_UP = 1,
  KEY_DOWN = 2,
  KEY_LEFT = 3,
  KEY_RIGHT = 4,
  KEY_OK = 5,
  KEY_BACK = 6
};

// Pure C++ FIFO queue for injected input events (host-testable).
class InputQueue {
private:
  static constexpr uint8_t kCapacity = 8;
  InputEvent buf_[kCapacity]{};
  uint8_t head_ = 0;
  uint8_t tail_ = 0;
  uint8_t count_ = 0;

public:
  bool push(InputEvent ev) {
    if (ev == KEY_NONE || count_ >= kCapacity) return false;
    buf_[tail_] = ev;
    tail_ = static_cast<uint8_t>((tail_ + 1) % kCapacity);
    ++count_;
    return true;
  }

  InputEvent pop() {
    if (count_ == 0) return KEY_NONE;
    InputEvent ev = buf_[head_];
    head_ = static_cast<uint8_t>((head_ + 1) % kCapacity);
    --count_;
    return ev;
  }

  uint8_t size() const { return count_; }
  void clear() { head_ = tail_ = count_ = 0; }
};

class InputManager {
private:
  InputQueue queue_;
  uint32_t lastDebounce_ = 0;

  void setupPin(int8_t pin);

public:
  void applyConfig(const SystemConfig& cfg);
  void inject(InputEvent ev);
  InputEvent poll(const SystemConfig& cfg);
};

extern InputManager inputMgr;
