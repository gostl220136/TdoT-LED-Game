#include "game.h"

namespace {
constexpr uint32_t kMaxStepMs = 100;  // ignore longer gaps so the ball never jumps far
}

Game::Game(const GameConfig& cfg, RandomFn rnd) : cfg_(cfg), rnd_(rnd) {}

void Game::pressButton(uint8_t player) {
  if (player < 2) pressed_[player] = true;
}

void Game::setLinkUp(bool up) { linkUp_ = up; }

bool Game::roll(uint8_t percent) { return (rnd_() % 100) < percent; }

void Game::enter(Phase p, uint32_t nowMs) {
  phase_ = p;
  phaseStartMs_ = nowMs;
}

void Game::startServe(uint32_t nowMs) {
  ball_.strip = rnd_() % 2;
  ball_.pos = 0.0f;
  ball_.dir = 1;
  ball_.speed = cfg_.startSpeed;
  enter(Phase::Serve, nowMs);
}

void Game::scorePoint(uint8_t scorer, uint32_t nowMs) {
  score_[scorer]++;
  highlight_ = scorer;
  enter(score_[scorer] >= cfg_.pointsToWin ? Phase::GameOver : Phase::Point, nowMs);
}

void Game::update(uint32_t nowMs) {
  if (!started_) {
    started_ = true;
    lastUpdateMs_ = nowMs;
  }
  uint32_t stepMs = nowMs - lastUpdateMs_;
  if (stepMs > kMaxStepMs) stepMs = kMaxStepMs;
  lastUpdateMs_ = nowMs;
  const uint32_t inPhase = nowMs - phaseStartMs_;

  // Link handling: freeze a running game while the slave is unreachable.
  if (!linkUp_ && (phase_ == Phase::Serve || phase_ == Phase::Rally)) {
    pausedFrom_ = phase_;
    enter(Phase::Paused, nowMs);
  }

  switch (phase_) {
    case Phase::Idle:
      if (linkUp_ && (pressed_[0] || pressed_[1])) {
        score_[0] = score_[1] = 0;
        startServe(nowMs);
      }
      break;

    case Phase::Paused:
      if (linkUp_) {
        if (pausedFrom_ == Phase::Serve) {
          enter(Phase::Serve, nowMs);  // give players the full serve delay again
        } else {
          enter(pausedFrom_, nowMs);
        }
      }
      break;

    case Phase::Serve:
      if (inPhase >= cfg_.serveDelayMs) enter(Phase::Rally, nowMs);
      break;

    case Phase::Rally: {
      // Pong-style hit: only counts while the ball is in the hit window at
      // the presser's end and moving towards them. Other presses are ignored.
      const float windowStart = static_cast<float>(cfg_.numPixels - cfg_.hitWindow);
      const uint8_t p = ball_.strip;
      if (pressed_[p] && ball_.dir > 0 && ball_.pos >= windowStart) {
        ball_.dir = -1;
        ball_.speed *= cfg_.speedup;
        if (ball_.speed > cfg_.maxSpeed) ball_.speed = cfg_.maxSpeed;
      }
      moveBall(stepMs / 1000.0f, nowMs);
      break;
    }

    case Phase::Point:
      if (inPhase >= cfg_.pointShowMs) startServe(nowMs);
      break;

    case Phase::GameOver:
      if (inPhase >= cfg_.gameOverMs) enter(Phase::Idle, nowMs);
      break;
  }

  pressed_[0] = pressed_[1] = false;
}

void Game::moveBall(float dt, uint32_t nowMs) {
  const float oldPos = ball_.pos;
  ball_.pos += ball_.dir * ball_.speed * dt;

  // Crossing: both strips cross at the same pixel. The ball keeps its
  // direction, so switching sends it to the other player's end (or the
  // other ESP's end on the way back).
  const float cross = static_cast<float>(cfg_.crossPixel);
  const bool passedCross = (oldPos < cross && ball_.pos >= cross) ||
                           (oldPos > cross && ball_.pos <= cross);
  if (passedCross && roll(cfg_.switchChance)) ball_.strip ^= 1;

  // ESP end: bounce back automatically.
  if (ball_.pos <= 0.0f) {
    ball_.pos = -ball_.pos;
    ball_.dir = 1;
  }

  // Player end: the ball left the strip without being hit.
  if (ball_.pos >= static_cast<float>(cfg_.numPixels)) {
    scorePoint(ball_.strip ^ 1, nowMs);
  }
}
