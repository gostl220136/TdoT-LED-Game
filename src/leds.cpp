#include "leds.h"

#include <FastLED.h>

#include "config.h"

namespace {
CRGB pixels[NUM_PIXELS];

bool flashOn(uint32_t nowMs) { return (nowMs / FLASH_PERIOD_MS) % 2 == 0; }

void drawHitZone(uint8_t myStrip) {
  CRGB c = CRGB(PLAYER_COLOR[myStrip]);
  c.nscale8(HIT_ZONE_DIM);
  for (uint16_t i = NUM_PIXELS - HIT_WINDOW; i < NUM_PIXELS; i++) pixels[i] = c;
}

void drawBall(const RenderState& rs) {
  if (rs.ballPos < 0.0f) return;
  const int head = static_cast<int>(rs.ballPos);
  if (head >= NUM_PIXELS) return;
  // Fading tail on the side the ball came from.
  for (int t = BALL_TRAIL_LENGTH; t >= 1; t--) {
    const int i = head - rs.ballDir * t;
    if (i < 0 || i >= NUM_PIXELS) continue;
    CRGB c = CRGB(BALL_COLOR);
    c.nscale8(255 / (t * 3));
    pixels[i] = c;
  }
  pixels[head] = CRGB(BALL_COLOR);
}
}  // namespace

void ledsBegin() {
  FastLED.addLeds<WS2811, LED_DATA_PIN, LED_COLOR_ORDER>(pixels, NUM_PIXELS);
  FastLED.setBrightness(LED_BRIGHTNESS);
  FastLED.clear(true);
}

void ledsRender(uint8_t myStrip, const RenderState& rs, uint32_t nowMs) {
  fill_solid(pixels, NUM_PIXELS, CRGB::Black);

  if (!rs.linkUp) {
    // No connection: blink the first pixels red.
    if (flashOn(nowMs)) fill_solid(pixels, 3, CRGB::Red);
    FastLED.show();
    return;
  }

  switch (rs.phase) {
    case Phase::Idle: {
      // Slow "breathing" in the player's colour: press to start.
      CRGB c = CRGB(PLAYER_COLOR[myStrip]);
      c.nscale8(beatsin8(12, 10, 120));
      fill_solid(pixels, NUM_PIXELS, c);
      break;
    }
    case Phase::Serve:
      drawHitZone(myStrip);
      if (rs.ballStrip == myStrip && flashOn(nowMs)) pixels[0] = CRGB(BALL_COLOR);
      break;
    case Phase::Rally:
      drawHitZone(myStrip);
      if (rs.ballStrip == myStrip) drawBall(rs);
      break;
    case Phase::Point:
      if (rs.highlightPlayer == myStrip && flashOn(nowMs)) {
        fill_solid(pixels, NUM_PIXELS, CRGB(PLAYER_COLOR[myStrip]));
      }
      break;
    case Phase::GameOver:
      if (rs.highlightPlayer == myStrip) {
        fill_rainbow(pixels, NUM_PIXELS, nowMs / 8, 255 / NUM_PIXELS);
      }
      break;
    case Phase::Paused:
      // Shouldn't show while the link is up, but keep it visible just in case.
      if (flashOn(nowMs)) fill_solid(pixels, 3, CRGB::Orange);
      break;
  }
  FastLED.show();
}
