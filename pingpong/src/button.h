// Push button between a GPIO and GND, using the internal pull-up.
//
// A press counts the moment the pin goes low, so there is no debounce delay
// on the hit; the bounces that follow are ignored for BUTTON_DEBOUNCE_MS.
#pragma once

#include <Arduino.h>

class Button {
 public:
  Button(uint8_t pin, uint16_t debounceMs) : pin_(pin), debounceMs_(debounceMs) {}

  void begin() {
    pinMode(pin_, INPUT_PULLUP);
    down_ = digitalRead(pin_) == LOW;
  }

  // True once for every press.
  bool pressed(uint32_t nowMs) {
    const bool down = digitalRead(pin_) == LOW;
    if (down == down_ || nowMs - changedMs_ < debounceMs_) return false;
    down_ = down;
    changedMs_ = nowMs;
    return down;
  }

 private:
  uint8_t pin_;
  uint16_t debounceMs_;
  bool down_ = false;
  uint32_t changedMs_ = 0;
};
