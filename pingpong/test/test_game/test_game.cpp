// Game logic tests, run on the PC: pio test -e native
#include <unity.h>

#include "game.h"

using namespace tennis;

namespace {

Settings testSettings() {
  Settings s;
  s.numLeds = 61;  // positions 0..60, center exactly at 30
  s.hitZoneLeds = 6;
  s.smashZoneLeds = 2;
  s.serveCrossMs = 2000;   // 30 LEDs/s
  s.fastestCrossMs = 500;  // 120 LEDs/s
  s.speedUpPerHit = 1.1f;
  s.smashBoost = 1.25f;
  s.switchChancePercent = 0;
  s.whiffLockoutMs = 400;
  s.pointShowMs = 1000;
  s.gameOverMinMs = 2000;
  s.pointsToWin = 11;
  return s;
}

// A game that is connected and waiting for Player 1 to serve, at t = 1000 ms.
struct Fixture {
  explicit Fixture(Settings s = testSettings()) : game(s) {
    game.seed(1234);
    game.setPeerConnected(true, now);
    game.newGame(now);
  }

  void run(uint32_t ms) {
    for (uint32_t end = now + ms; now < end;) {
      now += 1;
      game.update(now);
    }
  }

  // Runs until the ball is `distance` LEDs from the player's end (or the
  // phase changes).
  void runUntilDistance(uint8_t player, float distance) {
    for (int i = 0; i < 100000 && game.phase() == Phase::Rally; i++) {
      if (game.ballTarget() == player && game.distanceToEnd(player) <= distance) return;
      now += 1;
      game.update(now);
    }
  }

  void press(uint8_t player) { game.press(player, now); }

  // Lets the ball run out at the receiver's end: a point for the server.
  void losePoint(uint8_t loser) {
    if (game.phase() == Phase::Serve) {
      press(game.server());
    }
    for (int i = 0; i < 100000 && game.phase() == Phase::Rally; i++) {
      if (game.ballTarget() != loser) {
        // Make sure the ball heads to the loser.
        runUntilDistance(opponent(loser), 2.0f);
        press(opponent(loser));
      }
      now += 1;
      game.update(now);
    }
    run(testSettings().pointShowMs + 10);
  }

  Game game;
  uint32_t now = 1000;
};

void test_starts_waiting_until_peer_connects() {
  Game game(testSettings());
  game.newGame(0);
  TEST_ASSERT_EQUAL(int(Phase::WaitingForPeer), int(game.phase()));
  game.press(kPlayer1, 10);
  TEST_ASSERT_EQUAL(int(Phase::WaitingForPeer), int(game.phase()));
  game.setPeerConnected(true, 20);
  TEST_ASSERT_EQUAL(int(Phase::Serve), int(game.phase()));
  TEST_ASSERT_EQUAL(kPlayer1, game.server());
}

void test_only_server_can_serve() {
  Fixture f;
  TEST_ASSERT_EQUAL_FLOAT(0.0f, f.game.ballPos());
  f.press(kPlayer2);
  TEST_ASSERT_EQUAL(int(Phase::Serve), int(f.game.phase()));
  f.press(kPlayer1);
  TEST_ASSERT_EQUAL(int(Phase::Rally), int(f.game.phase()));
  TEST_ASSERT_EQUAL(1, f.game.ballDir());
}

void test_ball_crosses_table_in_serve_time() {
  Fixture f;
  f.press(kPlayer1);
  f.run(1000);  // half of serveCrossMs
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 30.0f, f.game.ballPos());
}

void test_hit_in_zone_returns_ball_faster() {
  Fixture f;
  f.press(kPlayer1);
  f.runUntilDistance(kPlayer2, 4.0f);
  const float speed = f.game.ballSpeed();
  f.press(kPlayer2);
  TEST_ASSERT_EQUAL(int(Phase::Rally), int(f.game.phase()));
  TEST_ASSERT_EQUAL(-1, f.game.ballDir());
  TEST_ASSERT_EQUAL(int(Event::Hit), int(f.game.lastEvent()));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, speed * 1.1f, f.game.ballSpeed());
}

void test_hit_in_last_leds_is_a_smash() {
  Fixture f;
  f.press(kPlayer1);
  f.runUntilDistance(kPlayer2, 1.0f);
  const float speed = f.game.ballSpeed();
  f.press(kPlayer2);
  TEST_ASSERT_EQUAL(int(Event::Smash), int(f.game.lastEvent()));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, speed * 1.1f * 1.25f, f.game.ballSpeed());
}

void test_speed_is_capped() {
  Fixture f;
  f.press(kPlayer1);
  for (int i = 0; i < 40; i++) {
    const uint8_t receiver = f.game.ballTarget();
    f.runUntilDistance(receiver, 1.0f);
    f.press(receiver);
    TEST_ASSERT_EQUAL(int(Phase::Rally), int(f.game.phase()));
  }
  TEST_ASSERT_FLOAT_WITHIN(0.01f, f.game.maxSpeed(), f.game.ballSpeed());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 120.0f, f.game.maxSpeed());
}

void test_press_too_early_locks_the_button() {
  Fixture f;
  f.press(kPlayer1);
  f.runUntilDistance(kPlayer2, 10.0f);  // outside the 6-LED zone
  f.press(kPlayer2);
  TEST_ASSERT_EQUAL(int(Event::Whiff), int(f.game.lastEvent()));
  TEST_ASSERT_EQUAL(1, f.game.ballDir());  // not returned
  TEST_ASSERT_TRUE(f.game.lockedOut(kPlayer2, f.now));

  // Ball now in the zone, but the button is still locked: the press is ignored.
  f.runUntilDistance(kPlayer2, 3.0f);
  TEST_ASSERT_TRUE(f.game.lockedOut(kPlayer2, f.now));
  f.press(kPlayer2);
  TEST_ASSERT_EQUAL(1, f.game.ballDir());

  // So the ball runs out: point for Player 1.
  f.run(500);
  TEST_ASSERT_EQUAL(int(Phase::Point), int(f.game.phase()));
  TEST_ASSERT_EQUAL(1, f.game.score(kPlayer1));
  TEST_ASSERT_EQUAL(0, f.game.score(kPlayer2));
}

void test_press_while_ball_flies_away_is_ignored() {
  Fixture f;
  f.press(kPlayer1);
  f.run(200);
  const uint8_t seq = f.game.eventSeq();
  f.press(kPlayer1);
  TEST_ASSERT_EQUAL(seq, f.game.eventSeq());
  TEST_ASSERT_FALSE(f.game.lockedOut(kPlayer1, f.now));
}

void test_miss_gives_point_to_other_player() {
  Fixture f;
  f.press(kPlayer1);
  f.run(2500);
  TEST_ASSERT_EQUAL(int(Phase::Point), int(f.game.phase()));
  TEST_ASSERT_EQUAL(1, f.game.score(kPlayer1));
  TEST_ASSERT_EQUAL(0, f.game.score(kPlayer2));
}

void test_ball_switches_strip_at_center() {
  Settings s = testSettings();
  s.switchChancePercent = 100;
  Fixture f(s);
  const uint8_t strip = f.game.ballStrip();
  f.press(kPlayer1);
  f.run(900);  // before the center
  TEST_ASSERT_EQUAL(strip, f.game.ballStrip());
  f.run(200);  // past it
  TEST_ASSERT_EQUAL(strip ^ 1, f.game.ballStrip());
  TEST_ASSERT_EQUAL(1, f.game.ballDir());  // still flying towards Player 2
  f.run(600);
  TEST_ASSERT_EQUAL(strip ^ 1, f.game.ballStrip());  // only once per crossing
}

void test_switch_chance_is_roughly_respected() {
  Settings s = testSettings();
  s.switchChancePercent = 35;
  Fixture f(s);
  f.press(kPlayer1);
  int switches = 0;
  const int crossings = 400;
  for (int i = 0; i < crossings; i++) {
    const uint8_t receiver = f.game.ballTarget();
    const uint8_t strip = f.game.ballStrip();
    f.runUntilDistance(receiver, 3.0f);
    if (f.game.ballStrip() != strip) switches++;
    f.press(receiver);
    TEST_ASSERT_EQUAL(int(Phase::Rally), int(f.game.phase()));
  }
  TEST_ASSERT_INT_WITHIN(40, 140, switches);  // 35 % of 400
}

void test_no_switch_when_chance_is_zero() {
  Fixture f;
  const uint8_t strip = f.game.ballStrip();
  f.press(kPlayer1);
  for (int i = 0; i < 50; i++) {
    const uint8_t receiver = f.game.ballTarget();
    f.runUntilDistance(receiver, 3.0f);
    f.press(receiver);
  }
  TEST_ASSERT_EQUAL(strip, f.game.ballStrip());
}

void test_serve_rotates_every_two_points() {
  Fixture f;
  // Player 2 loses every point; record who serves each one.
  const uint8_t expected[] = {0, 0, 1, 1, 0, 0, 1, 1};
  for (uint8_t i = 0; i < sizeof(expected); i++) {
    TEST_ASSERT_EQUAL(int(Phase::Serve), int(f.game.phase()));
    TEST_ASSERT_EQUAL_MESSAGE(expected[i], f.game.server(), "server");
    f.losePoint(kPlayer2);
  }
  TEST_ASSERT_EQUAL(8, f.game.score(kPlayer1));
}

void test_serve_alternates_every_point_at_deuce() {
  Fixture f;
  // Reach 10:10 by alternating losers.
  for (int i = 0; i < 10; i++) {
    f.losePoint(kPlayer2);
    f.losePoint(kPlayer1);
  }
  TEST_ASSERT_EQUAL(10, f.game.score(kPlayer1));
  TEST_ASSERT_EQUAL(10, f.game.score(kPlayer2));
  const uint8_t first = f.game.server();
  f.losePoint(kPlayer2);  // 11:10
  TEST_ASSERT_EQUAL(opponent(first), f.game.server());
  f.losePoint(kPlayer1);  // 11:11
  TEST_ASSERT_EQUAL(first, f.game.server());
}

void test_game_needs_two_point_lead() {
  Fixture f;
  for (int i = 0; i < 10; i++) {
    f.losePoint(kPlayer2);
    f.losePoint(kPlayer1);
  }
  f.losePoint(kPlayer2);  // 11:10, not over
  TEST_ASSERT_EQUAL(int(Phase::Serve), int(f.game.phase()));
  TEST_ASSERT_EQUAL(kNobody, f.game.winner());
  f.losePoint(kPlayer2);  // 12:10
  TEST_ASSERT_EQUAL(int(Phase::GameOver), int(f.game.phase()));
  TEST_ASSERT_EQUAL(kPlayer1, f.game.winner());
}

void test_straight_win_and_restart() {
  Fixture f;
  for (int i = 0; i < 11; i++) f.losePoint(kPlayer2);
  TEST_ASSERT_EQUAL(int(Phase::GameOver), int(f.game.phase()));
  TEST_ASSERT_EQUAL(kPlayer1, f.game.winner());
  TEST_ASSERT_EQUAL(11, f.game.score(kPlayer1));

  f.press(kPlayer2);  // too soon after winning: ignored
  TEST_ASSERT_EQUAL(int(Phase::GameOver), int(f.game.phase()));
  f.run(2000);
  f.press(kPlayer2);
  TEST_ASSERT_EQUAL(int(Phase::Serve), int(f.game.phase()));
  TEST_ASSERT_EQUAL(0, f.game.score(kPlayer1));
  TEST_ASSERT_EQUAL(kPlayer2, f.game.server());  // the other player starts game two
  TEST_ASSERT_EQUAL_FLOAT(60.0f, f.game.ballPos());
}

void test_disconnect_pauses_and_replays_point() {
  Fixture f;
  f.losePoint(kPlayer2);  // 1:0
  f.press(f.game.server());
  f.run(300);
  f.game.setPeerConnected(false, f.now);
  TEST_ASSERT_EQUAL(int(Phase::WaitingForPeer), int(f.game.phase()));
  f.run(5000);  // nothing moves meanwhile
  TEST_ASSERT_EQUAL(int(Phase::WaitingForPeer), int(f.game.phase()));
  f.game.setPeerConnected(true, f.now);
  TEST_ASSERT_EQUAL(int(Phase::Serve), int(f.game.phase()));
  TEST_ASSERT_EQUAL(1, f.game.score(kPlayer1));
  TEST_ASSERT_EQUAL(0, f.game.score(kPlayer2));
}

void test_view_matches_game() {
  Fixture f;
  f.press(kPlayer1);
  f.run(500);
  const View v = f.game.view(f.now);
  TEST_ASSERT_EQUAL(int(Phase::Rally), v.phase);
  TEST_ASSERT_EQUAL(f.game.ballStrip(), v.ballStrip);
  TEST_ASSERT_EQUAL_FLOAT(f.game.ballPos(), v.ballPos);
  TEST_ASSERT_EQUAL(61, v.numLeds);
  TEST_ASSERT_EQUAL(6, v.hitZoneLeds);
  TEST_ASSERT_EQUAL(500u, v.phaseAgeMs);
  TEST_ASSERT_EQUAL(int(Event::Serve), v.event);
  TEST_ASSERT_EQUAL(kPlayer1, v.eventPlayer);
  TEST_ASSERT_EQUAL(32u, sizeof(View));  // part of the UDP protocol
}

void test_long_stall_does_not_teleport_ball() {
  Fixture f;
  f.press(kPlayer1);
  f.now += 5000;  // e.g. a 5 s hang
  f.game.update(f.now);
  TEST_ASSERT_EQUAL(int(Phase::Rally), int(f.game.phase()));
  TEST_ASSERT_TRUE(f.game.ballPos() < 2.0f);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_starts_waiting_until_peer_connects);
  RUN_TEST(test_only_server_can_serve);
  RUN_TEST(test_ball_crosses_table_in_serve_time);
  RUN_TEST(test_hit_in_zone_returns_ball_faster);
  RUN_TEST(test_hit_in_last_leds_is_a_smash);
  RUN_TEST(test_speed_is_capped);
  RUN_TEST(test_press_too_early_locks_the_button);
  RUN_TEST(test_press_while_ball_flies_away_is_ignored);
  RUN_TEST(test_miss_gives_point_to_other_player);
  RUN_TEST(test_ball_switches_strip_at_center);
  RUN_TEST(test_switch_chance_is_roughly_respected);
  RUN_TEST(test_no_switch_when_chance_is_zero);
  RUN_TEST(test_serve_rotates_every_two_points);
  RUN_TEST(test_serve_alternates_every_point_at_deuce);
  RUN_TEST(test_game_needs_two_point_lead);
  RUN_TEST(test_straight_win_and_restart);
  RUN_TEST(test_disconnect_pauses_and_replays_point);
  RUN_TEST(test_view_matches_game);
  RUN_TEST(test_long_stall_does_not_teleport_ball);
  return UNITY_END();
}
