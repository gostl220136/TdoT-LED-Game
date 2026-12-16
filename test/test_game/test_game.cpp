// Game logic tests. Run on your PC with:  pio test -e native
#include <unity.h>

#include "game.h"

namespace {
// Controllable "random" source: returns the queued value.
uint32_t nextRandom = 0;
uint32_t fakeRandom() { return nextRandom; }
constexpr uint32_t kNoSwitch = 99;  // 99 % 100 >= 50 -> stay on strip
constexpr uint32_t kSwitch = 0;     // 0 % 100 < 50  -> switch strip

const GameConfig kCfg{50, 25, 5, 10.0f, 1.5f, 20.0f, 50, 5, 1000, 1500, 4000};

uint32_t now;

void step(Game& g, uint32_t ms) {
  // Advance in 10 ms ticks like the real loop.
  for (uint32_t t = 0; t < ms; t += 10) {
    now += 10;
    g.update(now);
  }
}

// Start a game with the ball on strip 0 and wait until it starts moving.
Game& startRally(Game& g) {
  g.setLinkUp(true);
  g.update(now);
  nextRandom = 0;  // strip 0 (0 % 2)
  g.pressButton(0);
  step(g, 10);
  nextRandom = kNoSwitch;  // stay on strip 0 at the crossing
  step(g, kCfg.serveDelayMs);
  return g;
}
}  // namespace

void setUp() {
  now = 1000;
  nextRandom = kNoSwitch;
}
void tearDown() {}

void test_idle_until_button() {
  Game g(kCfg, fakeRandom);
  g.setLinkUp(true);
  step(g, 500);
  TEST_ASSERT_EQUAL(Phase::Idle, g.phase());
  g.pressButton(1);
  step(g, 10);
  TEST_ASSERT_EQUAL(Phase::Serve, g.phase());
}

void test_no_start_without_link() {
  Game g(kCfg, fakeRandom);
  g.setLinkUp(false);
  g.pressButton(0);
  step(g, 10);
  TEST_ASSERT_EQUAL(Phase::Idle, g.phase());
}

void test_serve_then_rally() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  TEST_ASSERT_EQUAL(Phase::Rally, g.phase());
  TEST_ASSERT_EQUAL(0, g.ball().strip);
  TEST_ASSERT_EQUAL(1, g.ball().dir);
}

void test_miss_gives_point_to_other_player() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  step(g, 6000);  // 50 px at 10 px/s = 5 s
  TEST_ASSERT_EQUAL(Phase::Point, g.phase());
  TEST_ASSERT_EQUAL(0, g.score(0));
  TEST_ASSERT_EQUAL(1, g.score(1));
  TEST_ASSERT_EQUAL(1, g.highlightPlayer());
}

void test_hit_in_window_bounces_and_speeds_up() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  step(g, 4700);  // ball at ~47
  TEST_ASSERT_TRUE(g.ball().pos >= 45.0f);
  g.pressButton(0);
  step(g, 10);
  TEST_ASSERT_EQUAL(-1, g.ball().dir);
  TEST_ASSERT_EQUAL_FLOAT(15.0f, g.ball().speed);
  TEST_ASSERT_EQUAL(Phase::Rally, g.phase());
}

void test_press_outside_window_is_ignored() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  step(g, 2000);  // ball at ~20
  g.pressButton(0);
  step(g, 10);
  TEST_ASSERT_EQUAL(1, g.ball().dir);
  TEST_ASSERT_EQUAL_FLOAT(10.0f, g.ball().speed);
}

void test_wrong_player_cannot_hit() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  step(g, 4700);
  g.pressButton(1);  // ball is on strip 0
  step(g, 10);
  TEST_ASSERT_EQUAL(1, g.ball().dir);
}

void test_speed_is_capped() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  for (int i = 0; i < 5; i++) {
    while (g.ball().pos < 46.0f || g.ball().dir < 0) step(g, 10);
    g.pressButton(0);
    step(g, 10);
  }
  TEST_ASSERT_EQUAL_FLOAT(kCfg.maxSpeed, g.ball().speed);
}

void test_esp_end_bounces_back() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  step(g, 4700);
  g.pressButton(0);
  step(g, 10);
  // Travel back to the ESP end (47 px at 15 px/s ~ 3.1 s) and a bit further.
  step(g, 3300);
  TEST_ASSERT_EQUAL(1, g.ball().dir);
  TEST_ASSERT_EQUAL(Phase::Rally, g.phase());
}

void test_crossing_can_switch_strip() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  nextRandom = kSwitch;
  step(g, 2600);  // passes pixel 25
  TEST_ASSERT_EQUAL(1, g.ball().strip);
  TEST_ASSERT_EQUAL(1, g.ball().dir);  // keeps its direction
}

void test_crossing_can_keep_strip() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  nextRandom = kNoSwitch;
  step(g, 2600);
  TEST_ASSERT_EQUAL(0, g.ball().strip);
}

void test_point_then_new_serve() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  step(g, 6000);
  TEST_ASSERT_EQUAL(Phase::Point, g.phase());
  step(g, kCfg.pointShowMs);
  TEST_ASSERT_EQUAL(Phase::Serve, g.phase());
  TEST_ASSERT_EQUAL_FLOAT(kCfg.startSpeed, g.ball().speed);
}

void test_game_over_at_points_to_win_then_idle() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  for (int i = 0; i < kCfg.pointsToWin; i++) {
    nextRandom = 98;  // even -> serve on strip 0; 98 >= 50 -> never switch
    while (g.phase() != Phase::Point && g.phase() != Phase::GameOver) step(g, 10);
    if (g.phase() == Phase::Point) step(g, kCfg.pointShowMs + kCfg.serveDelayMs + 20);
  }
  TEST_ASSERT_EQUAL(Phase::GameOver, g.phase());
  TEST_ASSERT_EQUAL(5, g.score(1));
  TEST_ASSERT_EQUAL(1, g.highlightPlayer());
  step(g, kCfg.gameOverMs);
  TEST_ASSERT_EQUAL(Phase::Idle, g.phase());
}

void test_link_loss_pauses_and_resumes() {
  Game g(kCfg, fakeRandom);
  startRally(g);
  step(g, 1000);
  const float pos = g.ball().pos;
  g.setLinkUp(false);
  step(g, 2000);
  TEST_ASSERT_EQUAL(Phase::Paused, g.phase());
  TEST_ASSERT_EQUAL_FLOAT(pos, g.ball().pos);
  g.setLinkUp(true);
  step(g, 20);
  TEST_ASSERT_EQUAL(Phase::Rally, g.phase());
  TEST_ASSERT_TRUE(g.ball().pos > pos);
  TEST_ASSERT_TRUE(g.ball().pos < pos + 1.0f);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_idle_until_button);
  RUN_TEST(test_no_start_without_link);
  RUN_TEST(test_serve_then_rally);
  RUN_TEST(test_miss_gives_point_to_other_player);
  RUN_TEST(test_hit_in_window_bounces_and_speeds_up);
  RUN_TEST(test_press_outside_window_is_ignored);
  RUN_TEST(test_wrong_player_cannot_hit);
  RUN_TEST(test_speed_is_capped);
  RUN_TEST(test_esp_end_bounces_back);
  RUN_TEST(test_crossing_can_switch_strip);
  RUN_TEST(test_crossing_can_keep_strip);
  RUN_TEST(test_point_then_new_serve);
  RUN_TEST(test_game_over_at_points_to_win_then_idle);
  RUN_TEST(test_link_loss_pauses_and_resumes);
  return UNITY_END();
}
