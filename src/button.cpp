#include "button.h"

#include <Arduino.h>

#include "config.h"

void Button::begin() { pinMode(pin_, INPUT_PULLUP); }

bool Button::pressed() {
  const bool raw = digitalRead(pin_) == LOW;
  const uint32_t now = millis();
  if (raw != lastRaw_) {
    lastRaw_ = raw;
    lastChangeMs_ = now;
  }
  if (now - lastChangeMs_ >= DEBOUNCE_MS && raw != stableDown_) {
    stableDown_ = raw;
    return stableDown_;  // report only the press, not the release
  }
  return false;
}
