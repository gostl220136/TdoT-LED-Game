#include "render.h"

#include <math.h>

using tennis::Event;
using tennis::kPlayer1;
using tennis::Phase;
using tennis::View;

namespace {

const CRGB kPlayerColor[2] = {CRGB(0, 80, 255), CRGB(255, 30, 0)};  // Player 1 blue, Player 2 red
const CRGB kWhite = CRGB(255, 255, 255);
const CRGB kWaitingColor = CRGB(120, 0, 255);
const CRGB kSearchingColor = CRGB(255, 100, 0);

constexpr uint8_t kZoneLevel = 40;     // hit zones glow faintly
constexpr uint8_t kCenterLevel = 24;   // so does the crossing
constexpr uint32_t kHitFlashMs = 300;
constexpr uint32_t kSwitchFlashMs = 250;
constexpr uint32_t kPointFlashMs = 600;
constexpr uint32_t kCelebrateMs = 3000;  // matches Settings::gameOverMinMs

CRGB dim(CRGB c, uint8_t level) { return c.nscale8_video(level); }

uint8_t brighter(uint8_t a, uint8_t b) { return a > b ? a : b; }

// 255 at age 0, fading to 0 at duration.
uint8_t fadeOut(uint32_t age, uint32_t duration) {
  return age >= duration ? 0 : uint8_t(255 - age * 255 / duration);
}

// Addresses the strip by table position, so the drawing code never has to
// care which end the ESP is at.
class Strip {
 public:
  Strip(CRGB* leds, uint16_t count, uint8_t led0Player)
      : leds_(leds), count_(count), led0Player_(led0Player) {}

  uint16_t count() const { return count_; }

  void fill(const CRGB& c) { fill_solid(leds_, count_, c); }

  // t counts from Player 1's end.
  void set(int t, const CRGB& c) {
    if (t < 0 || t >= count_) return;
    leds_[led0Player_ == kPlayer1 ? t : count_ - 1 - t] = c;
  }

  // d counts from the given player's end.
  void setFromEnd(uint8_t player, int d, const CRGB& c) {
    set(player == kPlayer1 ? d : count_ - 1 - d, c);
  }

 private:
  CRGB* leds_;
  uint16_t count_;
  uint8_t led0Player_;
};

void drawZone(Strip& s, const View& v, uint8_t player, const CRGB& c) {
  for (int d = 0; d < v.hitZoneLeds; d++) s.setFromEnd(player, d, c);
}

void drawZones(Strip& s, const View& v) {
  for (uint8_t p = 0; p < 2; p++) {
    // A locked-out player's zone goes dark until they may press again.
    uint8_t level = (v.lockedOutMask & (1 << p)) ? 0 : kZoneLevel;
    CRGB color = kPlayerColor[p];
    const bool hit = (v.event == uint8_t(Event::Hit) || v.event == uint8_t(Event::Smash)) &&
                     v.eventPlayer == p && v.eventAgeMs < kHitFlashMs;
    if (hit) {
      level = brighter(level, fadeOut(v.eventAgeMs, kHitFlashMs));
      if (v.event == uint8_t(Event::Smash)) color = blend(color, kWhite, 128);
    }
    drawZone(s, v, p, dim(color, level));
  }
}

void drawCenter(Strip& s, const View& v) {
  uint8_t level = kCenterLevel;
  if (v.event == uint8_t(Event::Switch)) level = brighter(level, fadeOut(v.eventAgeMs, kSwitchFlashMs));
  const float center = (s.count() - 1) / 2.0f;  // between two LEDs if the count is even
  s.set(int(floorf(center)), dim(kWhite, level));
  s.set(int(ceilf(center)), dim(kWhite, level));
}

void drawBall(Strip& s, const View& v, const StripLayout& layout, bool visible) {
  if (!layout.ballOnAnyStrip && v.ballStrip != layout.strip) return;
  // Positions are in the master's LED units; rescale in case this strip differs.
  const float scale = v.numLeds > 1 ? float(s.count() - 1) / float(v.numLeds - 1) : 1.0f;
  const int head = int(lroundf(v.ballPos * scale));

  if (v.phase == uint8_t(Phase::Rally)) {
    // The tail has the color of the player who hit it.
    const CRGB tail = kPlayerColor[v.ballDir > 0 ? kPlayer1 : tennis::kPlayer2];
    uint8_t level = 160;
    for (int k = 1; k <= 4; k++, level /= 2) s.set(head - v.ballDir * k, dim(tail, level));
  }
  if (visible) s.set(head, kWhite);
}

// Points light up from each player's end; every fifth one is white.
void drawScore(Strip& s, const View& v) {
  const int most = s.count() / 2 - 1;
  for (uint8_t p = 0; p < 2; p++) {
    const int points = v.score[p] < most ? v.score[p] : most;
    for (int i = 0; i < points; i++) {
      s.setFromEnd(p, i, (i + 1) % 5 == 0 ? dim(kWhite, 160) : kPlayerColor[p]);
    }
  }
}

}  // namespace

void renderGame(const View& v, const StripLayout& layout, uint32_t nowMs, CRGB* leds,
                uint16_t count) {
  Strip s(leds, count, layout.led0Player);
  s.fill(CRGB::Black);

  switch (Phase(v.phase)) {
    case Phase::WaitingForPeer:
      // Master alone: purple breathing. The zones show which end is whose.
      s.fill(dim(kWaitingColor, beatsin8(15, 8, 70)));
      drawZone(s, v, kPlayer1, dim(kPlayerColor[0], 120));
      drawZone(s, v, tennis::kPlayer2, dim(kPlayerColor[1], 120));
      break;

    case Phase::Serve:
      drawCenter(s, v);
      drawZones(s, v);
      // The server's zone pulses: "your serve".
      drawZone(s, v, v.server, dim(kPlayerColor[v.server & 1], beatsin8(40, kZoneLevel, 200)));
      drawBall(s, v, layout, (nowMs / 250) % 2 == 0);
      break;

    case Phase::Rally:
      drawCenter(s, v);
      drawZones(s, v);
      drawBall(s, v, layout, true);
      break;

    case Phase::Point:
      // Flash in the scorer's color, then show the score.
      if (v.phaseAgeMs < kPointFlashMs) {
        s.fill(dim(kPlayerColor[v.lastScorer & 1], fadeOut(v.phaseAgeMs, kPointFlashMs)));
      } else {
        drawScore(s, v);
      }
      break;

    case Phase::GameOver: {
      const CRGB color = kPlayerColor[v.winner & 1];
      if (v.phaseAgeMs < kCelebrateMs) {
        // Waves in the winner's color.
        for (int t = 0; t < count; t++) s.set(t, dim(color, sin8(uint8_t(t * 24 - nowMs / 3))));
      } else {
        // Final score over a slow glow: press to play again.
        s.fill(dim(color, beatsin8(12, 4, 40)));
        drawScore(s, v);
      }
      break;
    }
  }
}

void renderSearching(uint32_t nowMs, CRGB* leds, uint16_t count) {
  // An orange dot sweeping back and forth: looking for the master's WiFi.
  fill_solid(leds, count, CRGB::Black);
  if (count < 2) return;
  const uint32_t period = 1600;
  const uint32_t half = period / 2;
  const uint32_t phase = nowMs % period;
  const uint32_t pos = (phase < half ? phase : period - phase) * (count - 1) / half;
  leds[pos] = kSearchingColor;
  if (pos > 0) leds[pos - 1] = dim(kSearchingColor, 60);
  if (pos + 1 < count) leds[pos + 1] = dim(kSearchingColor, 60);
}
