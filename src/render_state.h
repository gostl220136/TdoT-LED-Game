#pragma once
#include <stdint.h>
#include "game.h"

// What a board needs to draw its own strip. The master builds it from the
// game; the slave builds it from the last frame the master sent.
struct RenderState {
  bool linkUp = false;
  Phase phase = Phase::Idle;
  uint8_t ballStrip = 0;
  float ballPos = 0.0f;
  int8_t ballDir = 1;
  uint8_t highlightPlayer = 0;
};
