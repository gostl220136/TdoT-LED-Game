#pragma once
#include <stdint.h>

// Debounced push button between a GPIO and GND (internal pull-up).
class Button {
 public:
  explicit Button(uint8_t pin) : pin_(pin) {}
  void begin();
  // True once per press (on the moment it goes down).
  bool pressed();

 private:
  uint8_t pin_;
  bool stableDown_ = false;
  bool lastRaw_ = false;
  uint32_t lastChangeMs_ = 0;
};
