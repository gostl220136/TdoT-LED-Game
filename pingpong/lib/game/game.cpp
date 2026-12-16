#include "game.h"

namespace tennis {

namespace {

// Longest step the ball takes in one update, so a hiccup (WiFi, flash write)
// cannot teleport it past a player.
constexpr uint32_t kMaxStepMs = 50;

// Wrap-safe "a is later than b" for millisecond timestamps.
bool after(uint32_t a, uint32_t b) { return int32_t(a - b) > 0; }

}  // namespace

Game::Game(const Settings& settings) : s_(settings) {
  if (s_.numLeds < 2 * s_.hitZoneLeds + 2) s_.numLeds = 2 * s_.hitZoneLeds + 2;
  if (s_.smashZoneLeds > s_.hitZoneLeds) s_.smashZoneLeds = s_.hitZoneLeds;
  if (s_.fastestCrossMs == 0) s_.fastestCrossMs = 1;
  if (s_.serveCrossMs < s_.fastestCrossMs) s_.serveCrossMs = s_.fastestCrossMs;
}

void Game::seed(uint32_t seed) { rng_ = seed ? seed : 0x9E3779B9u; }

uint32_t Game::nextRandom() {
  // xorshift32: small, fast and good enough for a coin flip at the center.
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

float Game::serveSpeed() const { return lastIndex() * 1000.0f / s_.serveCrossMs; }

float Game::maxSpeed() const { return lastIndex() * 1000.0f / s_.fastestCrossMs; }

float Game::distanceToEnd(uint8_t player) const {
  return player == kPlayer1 ? pos_ : lastIndex() - pos_;
}

bool Game::lockedOut(uint8_t player, uint32_t nowMs) const {
  return player < 2 && after(lockoutUntilMs_[player], nowMs);
}

void Game::emit(Event event, uint8_t player, uint32_t nowMs) {
  event_ = event;
  eventPlayer_ = player;
  eventMs_ = nowMs;
  eventSeq_++;
}

void Game::enterPhase(Phase phase, uint32_t nowMs) {
  phase_ = phase;
  phaseStartMs_ = nowMs;
}

void Game::newGame(uint32_t nowMs) {
  score_[0] = score_[1] = 0;
  lastScorer_ = kNobody;
  winner_ = kNobody;
  firstServer_ = nextFirstServer_;
  nextFirstServer_ = opponent(firstServer_);  // the next game starts the other way
  emit(Event::NewGame, kNobody, nowMs);
  setupServe(nowMs);
  if (!peerConnected_) enterPhase(Phase::WaitingForPeer, nowMs);
}

void Game::setPeerConnected(bool connected, uint32_t nowMs) {
  if (connected == peerConnected_) return;
  peerConnected_ = connected;
  if (!connected) {
    enterPhase(Phase::WaitingForPeer, nowMs);
  } else if (winner_ != kNobody) {
    newGame(nowMs);
  } else {
    setupServe(nowMs);  // replay the interrupted point
  }
}

// Table tennis rules: the serve changes every two points, and every point once
// both players have pointsToWin-1 (deuce).
uint8_t Game::serverFor(uint8_t score1, uint8_t score2) const {
  const uint16_t total = uint16_t(score1) + score2;
  const uint8_t deuce = s_.pointsToWin - 1;
  auto regular = [this](uint16_t points) { return uint8_t(firstServer_ ^ ((points / 2) & 1)); };
  if (score1 >= deuce && score2 >= deuce) {
    const uint16_t deuceStart = uint16_t(2 * deuce);
    return uint8_t(regular(deuceStart) ^ ((total - deuceStart) & 1));
  }
  return regular(total);
}

void Game::setupServe(uint32_t nowMs) {
  server_ = serverFor(score_[0], score_[1]);
  strip_ = (score_[0] + score_[1]) & 1;  // alternate the diagonal every point
  dir_ = server_ == kPlayer1 ? 1 : -1;
  pos_ = server_ == kPlayer1 ? 0.0f : lastIndex();
  speed_ = 0.0f;
  lockoutUntilMs_[0] = lockoutUntilMs_[1] = nowMs;
  enterPhase(Phase::Serve, nowMs);
}

void Game::scorePoint(uint8_t scorer, uint32_t nowMs) {
  if (score_[scorer] < 255) score_[scorer]++;
  lastScorer_ = scorer;
  const uint8_t other = opponent(scorer);
  if (score_[scorer] >= s_.pointsToWin && score_[scorer] >= score_[other] + 2) {
    winner_ = scorer;
  }
  speed_ = 0.0f;
  enterPhase(Phase::Point, nowMs);
  emit(Event::Point, scorer, nowMs);
}

void Game::update(uint32_t nowMs) {
  if (!clockStarted_) {
    clockStarted_ = true;
    lastUpdateMs_ = nowMs;
  }
  uint32_t elapsed = nowMs - lastUpdateMs_;
  if (!after(nowMs, lastUpdateMs_)) elapsed = 0;
  lastUpdateMs_ = nowMs;
  if (elapsed > kMaxStepMs) elapsed = kMaxStepMs;

  switch (phase_) {
    case Phase::Rally: {
      const float center = lastIndex() / 2.0f;
      const float before = pos_;
      pos_ += dir_ * speed_ * (elapsed / 1000.0f);

      const bool crossedCenter =
          dir_ > 0 ? (before < center && pos_ >= center) : (before > center && pos_ <= center);
      if (crossedCenter && nextRandom() % 100 < s_.switchChancePercent) {
        strip_ ^= 1;
        emit(Event::Switch, kNobody, nowMs);
      }

      // Past the last LED: the player it flew towards missed it.
      const uint8_t target = ballTarget();
      if (distanceToEnd(target) < -0.5f) scorePoint(opponent(target), nowMs);
      break;
    }
    case Phase::Point:
      if (nowMs - phaseStartMs_ >= s_.pointShowMs) {
        if (winner_ != kNobody) {
          enterPhase(Phase::GameOver, nowMs);
          emit(Event::GameWon, winner_, nowMs);
        } else {
          setupServe(nowMs);
        }
      }
      break;
    default:
      break;
  }
}

void Game::press(uint8_t player, uint32_t nowMs) {
  if (player > kPlayer2) return;
  update(nowMs);  // judge the press against where the ball is right now

  switch (phase_) {
    case Phase::Serve:
      if (player == server_) {
        speed_ = serveSpeed();
        enterPhase(Phase::Rally, nowMs);
        emit(Event::Serve, player, nowMs);
      }
      break;

    case Phase::Rally: {
      // Pressing while the ball flies away from you does nothing.
      if (ballTarget() != player || lockedOut(player, nowMs)) break;

      // LED k (counted from the end) covers distances k-0.5 .. k+0.5, so the
      // zone of the last N LEDs ends at N-0.5.
      const float distance = distanceToEnd(player);
      if (distance < s_.hitZoneLeds - 0.5f) {
        const bool smash = distance < s_.smashZoneLeds - 0.5f;
        float speed = speed_ * s_.speedUpPerHit * (smash ? s_.smashBoost : 1.0f);
        if (speed > maxSpeed()) speed = maxSpeed();
        speed_ = speed;
        dir_ = int8_t(-dir_);
        emit(smash ? Event::Smash : Event::Hit, player, nowMs);
      } else {
        // Too early. Locking the button stops players from just mashing it.
        lockoutUntilMs_[player] = nowMs + s_.whiffLockoutMs;
        emit(Event::Whiff, player, nowMs);
      }
      break;
    }

    case Phase::GameOver:
      if (nowMs - phaseStartMs_ >= s_.gameOverMinMs) newGame(nowMs);
      break;

    default:
      break;
  }
}

View Game::view(uint32_t nowMs) const {
  View v = {};
  v.phase = uint8_t(phase_);
  v.ballStrip = strip_;
  v.ballDir = dir_;
  v.server = server_;
  v.score[0] = score_[0];
  v.score[1] = score_[1];
  v.lastScorer = lastScorer_;
  v.winner = winner_;
  v.event = uint8_t(event_);
  v.eventPlayer = eventPlayer_;
  v.eventSeq = eventSeq_;
  v.lockedOutMask = uint8_t((lockedOut(kPlayer1, nowMs) ? 1 : 0) | (lockedOut(kPlayer2, nowMs) ? 2 : 0));
  v.numLeds = s_.numLeds;
  v.hitZoneLeds = s_.hitZoneLeds;
  v.ballPos = pos_;
  v.ballSpeed = phase_ == Phase::Rally ? speed_ : 0.0f;
  v.phaseAgeMs = nowMs - phaseStartMs_;
  v.eventAgeMs = event_ == Event::None ? 0xFFFFFFFFu : nowMs - eventMs_;
  return v;
}

}  // namespace tennis
