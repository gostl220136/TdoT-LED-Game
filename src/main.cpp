// VTennis - TdoT LED game
// One firmware for both boards. The build environment picks the role:
//   pio run -e master   /   pio run -e slave
#include <Arduino.h>

#include "button.h"
#include "config.h"
#include "game.h"
#include "leds.h"
#include "net.h"

#ifndef VTENNIS_ROLE_MASTER
#error "Build with -e master or -e slave (sets VTENNIS_ROLE_MASTER)"
#endif

namespace {
constexpr uint32_t LED_REFRESH_MS = 10;
Button button(BUTTON_PIN);
uint32_t lastLedMs = 0;

bool ledsDue(uint32_t now) {
  if (now - lastLedMs < LED_REFRESH_MS) return false;
  lastLedMs = now;
  return true;
}
}  // namespace

#if VTENNIS_ROLE_MASTER
// ================================================================= master
namespace {
uint32_t hwRandom() { return esp_random(); }

const GameConfig kGameConfig{
    NUM_PIXELS,       CROSS_PIXEL,   HIT_WINDOW,     BALL_START_SPEED,
    BALL_SPEEDUP,     BALL_MAX_SPEED, CROSS_SWITCH_CHANCE, POINTS_TO_WIN,
    SERVE_DELAY_MS,   POINT_SHOW_MS, GAME_OVER_MS,
};
Game game(kGameConfig, hwRandom);
uint32_t frameSeq = 0;
uint32_t lastFrameMs = 0;
Phase lastPhase = Phase::Idle;
}  // namespace

void setup() {
  Serial.begin(115200);
  ledsBegin();
  button.begin();
  master_net::begin();
}

void loop() {
  const uint32_t now = millis();
  master_net::poll();

  if (button.pressed()) game.pressButton(0);
  if (master_net::takeSlavePresses() > 0) game.pressButton(1);
  game.setLinkUp(master_net::linkUp());
  game.update(now);

  if (game.phase() != lastPhase) {
    lastPhase = game.phase();
    Serial.printf("[master] phase %d  score %d:%d\n", static_cast<int>(lastPhase), game.score(0),
                  game.score(1));
  }

  if (now - lastFrameMs >= FRAME_INTERVAL_MS) {
    lastFrameMs = now;
    const Ball& b = game.ball();
    FrameMsg msg{PROTO_MAGIC,
                 PROTO_VERSION,
                 MSG_FRAME,
                 ++frameSeq,
                 static_cast<uint8_t>(game.phase()),
                 b.strip,
                 b.pos,
                 b.dir,
                 {game.score(0), game.score(1)},
                 game.highlightPlayer()};
    master_net::sendFrame(msg);
  }

  if (ledsDue(now)) {
    RenderState rs;
    rs.linkUp = master_net::linkUp();
    rs.phase = game.phase();
    rs.ballStrip = game.ball().strip;
    rs.ballPos = game.ball().pos;
    rs.ballDir = game.ball().dir;
    rs.highlightPlayer = game.highlightPlayer();
    ledsRender(0, rs, now);
  }
}

#else
// ================================================================== slave
void setup() {
  Serial.begin(115200);
  ledsBegin();
  button.begin();
  slave_net::begin();
}

void loop() {
  const uint32_t now = millis();
  slave_net::poll();
  if (button.pressed()) slave_net::countPress();
  slave_net::sendStatusIfDue();
  if (ledsDue(now)) ledsRender(1, slave_net::state(), now);
}
#endif
