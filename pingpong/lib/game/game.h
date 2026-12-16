// Game logic for LED table tennis.
//
// Pure C++ with no Arduino dependencies, so it runs on the ESP32 (master)
// and in the native unit tests (`pio test -e native`).
//
// Coordinates: both strips are measured along the length of the table.
// Position 0 is Player 1's end and position numLeds-1 is Player 2's end, on
// both strips. The strips cross in the middle, so position (numLeds-1)/2 is
// the same physical spot on both of them; that is where the ball may change
// strips.
#pragma once

#include <stdint.h>

namespace tennis {

constexpr uint8_t kPlayer1 = 0;  // stands at position 0
constexpr uint8_t kPlayer2 = 1;  // stands at position numLeds - 1
constexpr uint8_t kNobody = 0xFF;

inline uint8_t opponent(uint8_t player) { return player ^ 1; }

enum class Phase : uint8_t {
  WaitingForPeer = 0,  // the other ESP is not connected; the game is paused
  Serve = 1,           // ball rests at the server's end until they press
  Rally = 2,           // ball in play
  Point = 3,           // a point was just scored; the score is shown
  GameOver = 4,        // someone won; any press (after a pause) starts anew
};

enum class Event : uint8_t {
  None = 0,
  Serve,    // eventPlayer served
  Hit,      // eventPlayer returned the ball
  Smash,    // eventPlayer returned the ball in the very last LEDs: faster
  Whiff,    // eventPlayer pressed too early; their button is locked briefly
  Switch,   // the ball changed strips at the crossing
  Point,    // eventPlayer scored
  GameWon,  // eventPlayer won the game
  NewGame,  // scores were reset
};

struct Settings {
  uint16_t numLeds = 60;           // LEDs per strip
  uint8_t hitZoneLeds = 6;         // the ball can be hit in the last N LEDs
  uint8_t smashZoneLeds = 2;       // hits in the last N LEDs return faster
  uint16_t serveCrossMs = 2200;    // time a serve takes to cross the table
  uint16_t fastestCrossMs = 800;   // the ball never gets faster than this
  float speedUpPerHit = 1.08f;     // every return is this much faster
  float smashBoost = 1.25f;        // extra factor for a smash
  uint8_t switchChancePercent = 35;  // chance to change strips at the center
  uint16_t whiffLockoutMs = 400;   // button lock after pressing too early
  uint16_t pointShowMs = 2500;     // how long the score is shown after a point
  uint16_t gameOverMinMs = 3000;   // celebration time before a restart press
  uint8_t pointsToWin = 11;        // and win by two
};

// Everything needed to draw the game. The master builds one every frame,
// draws its own strip from it and sends it to the slave over UDP.
#pragma pack(push, 1)
struct View {
  uint8_t phase;          // Phase
  uint8_t ballStrip;      // 0 = master's strip, 1 = slave's strip
  int8_t ballDir;         // +1 = towards Player 2, -1 = towards Player 1
  uint8_t server;         // who serves (or served) this point
  uint8_t score[2];
  uint8_t lastScorer;     // kNobody before the first point
  uint8_t winner;         // kNobody until the game is won
  uint8_t event;          // Event: the most recent one
  uint8_t eventPlayer;    // player of that event, or kNobody
  uint8_t eventSeq;       // increments with every event
  uint8_t lockedOutMask;  // bit 0: Player 1 locked out, bit 1: Player 2
  uint16_t numLeds;       // master's LED count; positions are in its units
  uint8_t hitZoneLeds;
  uint8_t reserved;
  float ballPos;          // 0 .. numLeds-1, from Player 1's end
  float ballSpeed;        // LEDs per second
  uint32_t phaseAgeMs;    // time since the phase started
  uint32_t eventAgeMs;    // time since the last event
};
#pragma pack(pop)

class Game {
 public:
  explicit Game(const Settings& settings = Settings());

  void seed(uint32_t seed);

  // Resets the score and gets ready for the first serve.
  void newGame(uint32_t nowMs);

  // Pauses the game while the other ESP is unreachable. When it comes back,
  // the interrupted point is replayed.
  void setPeerConnected(bool connected, uint32_t nowMs);

  // A player pressed their button.
  void press(uint8_t player, uint32_t nowMs);

  // Advances the ball. Call it as often as possible.
  void update(uint32_t nowMs);

  View view(uint32_t nowMs) const;

  Phase phase() const { return phase_; }
  uint8_t score(uint8_t player) const { return score_[player]; }
  uint8_t server() const { return server_; }
  uint8_t winner() const { return winner_; }
  uint8_t ballStrip() const { return strip_; }
  float ballPos() const { return pos_; }
  int8_t ballDir() const { return dir_; }
  float ballSpeed() const { return speed_; }
  uint8_t eventSeq() const { return eventSeq_; }
  Event lastEvent() const { return event_; }
  const Settings& settings() const { return s_; }

  // Which player the ball is flying towards.
  uint8_t ballTarget() const { return dir_ > 0 ? kPlayer2 : kPlayer1; }
  // LEDs between the ball and that player's last LED (negative: past it).
  float distanceToEnd(uint8_t player) const;
  bool lockedOut(uint8_t player, uint32_t nowMs) const;

  float serveSpeed() const;  // LEDs per second
  float maxSpeed() const;    // LEDs per second

 private:
  void enterPhase(Phase phase, uint32_t nowMs);
  void setupServe(uint32_t nowMs);
  void scorePoint(uint8_t scorer, uint32_t nowMs);
  void emit(Event event, uint8_t player, uint32_t nowMs);
  uint8_t serverFor(uint8_t score1, uint8_t score2) const;
  uint32_t nextRandom();
  float lastIndex() const { return float(s_.numLeds - 1); }

  Settings s_;
  Phase phase_ = Phase::WaitingForPeer;
  bool peerConnected_ = false;
  bool clockStarted_ = false;
  uint32_t lastUpdateMs_ = 0;
  uint32_t phaseStartMs_ = 0;
  uint32_t eventMs_ = 0;
  uint32_t lockoutUntilMs_[2] = {0, 0};

  uint8_t score_[2] = {0, 0};
  uint8_t firstServer_ = kPlayer1;  // who served first in this game
  uint8_t nextFirstServer_ = kPlayer1;
  uint8_t server_ = kPlayer1;
  uint8_t lastScorer_ = kNobody;
  uint8_t winner_ = kNobody;

  uint8_t strip_ = 0;
  int8_t dir_ = 1;
  float pos_ = 0.0f;
  float speed_ = 0.0f;

  Event event_ = Event::None;
  uint8_t eventPlayer_ = kNobody;
  uint8_t eventSeq_ = 0;

  uint32_t rng_ = 0x9E3779B9u;
};

}  // namespace tennis
