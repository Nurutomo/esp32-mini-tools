#include "input_manager.h"
#include <Arduino.h>

InputManager inputMgr;

void InputManager::setupPin(int8_t pin) {
  if (isValidGpioPin(pin)) {
    pinMode(pin, INPUT_PULLUP);
  }
}

void InputManager::applyConfig(const SystemConfig& cfg) {
  setupPin(cfg.btnUp);
  setupPin(cfg.btnDown);
  setupPin(cfg.btnLeft);
  setupPin(cfg.btnRight);
  setupPin(cfg.btnOk);
  setupPin(cfg.btnBack);
}

void InputManager::inject(InputEvent ev) {
  queue_.push(ev);
}

InputEvent InputManager::poll(const SystemConfig& cfg) {
  const InputEvent queued = queue_.pop();
  if (queued != KEY_NONE) {
    return queued;
  }

  const uint32_t now = millis();
  if (now - lastDebounce_ < 160) return KEY_NONE;

  auto check = [&](int8_t pin, InputEvent ev) -> InputEvent {
    if (isValidGpioPin(pin) && digitalRead(pin) == LOW) {
      lastDebounce_ = now;
      return ev;
    }
    return KEY_NONE;
  };

  InputEvent e;
  if ((e = check(cfg.btnUp, KEY_UP)) != KEY_NONE) return e;
  if ((e = check(cfg.btnDown, KEY_DOWN)) != KEY_NONE) return e;
  if ((e = check(cfg.btnLeft, KEY_LEFT)) != KEY_NONE) return e;
  if ((e = check(cfg.btnRight, KEY_RIGHT)) != KEY_NONE) return e;
  if ((e = check(cfg.btnOk, KEY_OK)) != KEY_NONE) return e;
  if ((e = check(cfg.btnBack, KEY_BACK)) != KEY_NONE) return e;

  return KEY_NONE;
}
