#pragma once
// VTennis game logic. Plain C++ with no Arduino code, so it runs on the
// ESP32 and in the native unit tests alike. Only the master runs it.
//
// Strip / player numbering: 0 = master's strip, 1 = slave's strip.
// Player p stands at the far end of strip p. Pixel 0 is the ESP end.
#include <stdint.h>

enum class Phase : uint8_t {
  Idle = 0,   // waiting for any button to start a game
  Serve,      // ball waits at the ESP end of a random strip
  Rally,      // ball is moving
  Point,      // someone scored, scorer's strip flashes
  GameOver,   // someone reached POINTS_TO_WIN
  Paused,     // wireless link lost during a game
};

struct GameConfig {
  uint16_t numPixels;
  uint16_t crossPixel;
  uint16_t hitWindow;
  float startSpeed;
  float speedup;
  float maxSpeed;
  uint8_t switchChance;  // percent
  uint8_t pointsToWin;
  uint32_t serveDelayMs;
  uint32_t pointShowMs;
  uint32_t gameOverMs;
};

struct Ball {
  uint8_t strip = 0;
  float pos = 0.0f;   // in pixels, 0 = ESP end
  int8_t dir = 1;     // +1 towards the player, -1 towards the ESP
  float speed = 0.0f; // pixels per second
};

class Game {
 public:
  using RandomFn = uint32_t (*)();

  Game(const GameConfig& cfg, RandomFn rnd);

  // Register a button press by player 0 or 1. Handled on the next update().
  void pressButton(uint8_t player);
  // Tell the game whether the slave is reachable. A game pauses while it isn't.
  void setLinkUp(bool up);
  // Advance the game to the given time.
  void update(uint32_t nowMs);

  Phase phase() const { return phase_; }
  const Ball& ball() const { return ball_; }
  uint8_t score(uint8_t player) const { return score_[player]; }
  // Last player who scored (Point) or the winner (GameOver).
  uint8_t highlightPlayer() const { return highlight_; }

 private:
  void enter(Phase p, uint32_t nowMs);
  void startServe(uint32_t nowMs);
  void moveBall(float dt, uint32_t nowMs);
  void scorePoint(uint8_t scorer, uint32_t nowMs);
  bool roll(uint8_t percent);

  GameConfig cfg_;
  RandomFn rnd_;
  Phase phase_ = Phase::Idle;
  Phase pausedFrom_ = Phase::Idle;
  Ball ball_;
  uint8_t score_[2] = {0, 0};
  uint8_t highlight_ = 0;
  bool pressed_[2] = {false, false};
  bool linkUp_ = false;
  bool started_ = false;
  uint32_t phaseStartMs_ = 0;
  uint32_t lastUpdateMs_ = 0;
};
