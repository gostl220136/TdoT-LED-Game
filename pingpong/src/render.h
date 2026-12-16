// Draws the game onto one strip.
#pragma once

#include <FastLED.h>

#include "game.h"

struct StripLayout {
  uint8_t strip;        // 0 = master's strip, 1 = slave's strip
  uint8_t led0Player;   // the player at whose end LED #0 sits
  bool ballOnAnyStrip;  // solo mode: draw the ball whichever strip it is on
};

void renderGame(const tennis::View& view, const StripLayout& layout, uint32_t nowMs, CRGB* leds,
                uint16_t count);

// Slave only: nothing has arrived from the master yet (or for a while).
void renderSearching(uint32_t nowMs, CRGB* leds, uint16_t count);
