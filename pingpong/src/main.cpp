// LED table tennis: two ESP32s, two LED strips laid as the diagonals of a
// table, one button per player. See README.md.
//
//   env:master  runs the game, opens the WiFi, draws strip 0
//   env:slave   joins the WiFi, sends its button, draws strip 1
//   env:solo    one ESP alone against a bot, for testing
#include <Arduino.h>
#include <FastLED.h>

#include "button.h"
#include "config.h"
#include "game.h"
#include "net.h"
#include "render.h"
#include "web.h"

static CRGB leds[NUM_LEDS];
static Button button(BUTTON_PIN, BUTTON_DEBOUNCE_MS);
static const StripLayout kLayout = {IS_MASTER ? uint8_t(0) : uint8_t(1), LED0_AT_PLAYER,
                                    SOLO_MODE != 0};
static uint32_t lastFrameMs = 0;
static uint32_t lastWebMs = 0;

static void setupLeds() {
  FastLED.addLeds<LED_CHIPSET, LED_PIN, LED_COLOR_ORDER>(leds, NUM_LEDS);
  FastLED.setBrightness(LED_BRIGHTNESS);
  FastLED.setMaxPowerInVoltsAndMilliamps(LED_VOLTS, LED_MAX_MILLIAMPS);
  FastLED.clear(true);
}

// Hands the web page a fresh snapshot ten times a second.
static void publishToWeb(const WebSnapshot& snapshot, uint32_t nowMs) {
  if (nowMs - lastWebMs < 100) return;
  lastWebMs = nowMs;
  webPublish(snapshot);
}

static bool frameDue(uint32_t nowMs) {
  if (nowMs - lastFrameMs < FRAME_INTERVAL_MS) return false;
  lastFrameMs = nowMs;
  return true;
}

// The local button, or a 'p' typed into the serial monitor (for testing from
// the PC without touching the board).
static bool localPress(uint32_t nowMs) {
  bool pressed = button.pressed(nowMs);
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c == 'p' || c == 'P') pressed = true;
  }
  return pressed;
}

// Why the chip last restarted: a brownout means the power supply sagged.
static const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on / EN button";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT: return "BROWNOUT (power supply too weak)";
    default: return "other";
  }
}

#if IS_MASTER
// ===================================================================== master

using namespace tennis;

static Settings makeSettings() {
  Settings s;
  s.numLeds = NUM_LEDS;
  s.hitZoneLeds = HIT_ZONE_LEDS;
  s.smashZoneLeds = SMASH_ZONE_LEDS;
  s.serveCrossMs = SERVE_CROSS_MS;
  s.fastestCrossMs = FASTEST_CROSS_MS;
  s.speedUpPerHit = SPEED_UP_PER_HIT;
  s.smashBoost = SMASH_BOOST;
  s.switchChancePercent = SWITCH_CHANCE_PERCENT;
  s.whiffLockoutMs = WHIFF_LOCKOUT_MS;
  s.pointsToWin = POINTS_TO_WIN;
  return s;
}

static Game game(makeSettings());
static uint8_t loggedEventSeq = 0;

#if SOLO_MODE
// Plays Player 2: serves after a moment, returns most balls, misses some.
static void runBot(uint32_t nowMs) {
  static int8_t lastDir = 0;
  static float aim = 1.0f;
  static bool willMiss = false;

  const uint8_t bot = SLAVE_PLAYER;
  if (game.phase() == Phase::Serve && game.server() == bot) {
    static uint32_t serveAt = 0;
    if (serveAt == 0) serveAt = nowMs + 1200;
    if (int32_t(nowMs - serveAt) >= 0) {
      game.press(bot, nowMs);
      serveAt = 0;
    }
  }
  if (game.phase() != Phase::Rally) {
    lastDir = 0;
    return;
  }
  if (game.ballDir() != lastDir) {
    // Ball changed direction: decide how this return goes.
    lastDir = game.ballDir();
    aim = 0.2f + (esp_random() % 1000) / 1000.0f * (HIT_ZONE_LEDS - 1);
    willMiss = esp_random() % 100 < 15;
  }
  if (game.ballTarget() == bot && !willMiss && game.distanceToEnd(bot) <= aim) {
    game.press(bot, nowMs);
  }
}
#endif

static void logEvents(const View& v) {
  if (v.eventSeq == loggedEventSeq) return;
  loggedEventSeq = v.eventSeq;
  const unsigned who = v.eventPlayer + 1u;
  switch (Event(v.event)) {
    case Event::Serve:
      Serial.printf("P%u serves on strip %u (pos %.1f, %.1f LEDs/s)\n", who, v.ballStrip, v.ballPos,
                    v.ballSpeed);
      break;
    case Event::Hit:
    case Event::Smash:
      Serial.printf("P%u %s at LED %.1f (%.1f LEDs/s)\n", who,
                    Event(v.event) == Event::Smash ? "SMASH" : "hits", v.ballPos, v.ballSpeed);
      break;
    case Event::Whiff: Serial.printf("P%u pressed too early\n", who); break;
    case Event::Switch: Serial.printf("ball switches to strip %u\n", v.ballStrip); break;
    case Event::Point:
      Serial.printf("point for P%u  ->  %u : %u\n", who, v.score[0], v.score[1]);
      break;
    case Event::GameWon: Serial.printf("*** P%u wins %u : %u ***\n", who, v.score[0], v.score[1]); break;
    case Event::NewGame: Serial.println("new game"); break;
    default: break;
  }
}

// In solo mode it only opens the WiFi, for the web page.
static MasterLink peerLink;
static const proto::Rules kRules = proto::rulesFrom(game.settings());

void setup() {
  Serial.begin(115200);
  Serial.printf("\nLED tennis: %s, %d LEDs on GPIO %d, button on GPIO %d\n",
                SOLO_MODE ? "MASTER (solo test)" : "MASTER", NUM_LEDS, LED_PIN, BUTTON_PIN);
  Serial.printf("last restart: %s\n", resetReason());
  setupLeds();
  button.begin();
  game.seed(esp_random());
  peerLink.begin();
  webBegin(resetReason());
#if SOLO_MODE
  game.setPeerConnected(true, millis());
#endif
  game.newGame(millis());
}

void loop() {
  const uint32_t now = millis();

  if (localPress(now)) {
    Serial.println("[button] P1 pressed");
    game.press(MASTER_PLAYER, now);
  }
#if SOLO_MODE
  runBot(now);
#else
  for (uint8_t n = peerLink.poll(now); n > 0; n--) {
    Serial.println("[button] P2 pressed (from slave)");
    game.press(SLAVE_PLAYER, now);
  }
  game.setPeerConnected(peerLink.peerConnected(now), now);
#endif
  game.update(now);

  const View view = game.view(now);
#if SOLO_MODE
  publishToWeb({view, kRules, true, true, LinkStats()}, now);
#else
  peerLink.sendState(view, kRules, now);
  publishToWeb({view, kRules, true, peerLink.peerConnected(now), peerLink.stats()}, now);
#endif
  logEvents(view);

  if (frameDue(now)) {
    renderGame(view, kLayout, now, leds, NUM_LEDS);
    FastLED.show();
  }
}

#else
// ====================================================================== slave

static SlaveLink peerLink;

void setup() {
  Serial.begin(115200);
  Serial.printf("\nLED tennis: SLAVE, %d LEDs on GPIO %d, button on GPIO %d\n", NUM_LEDS, LED_PIN,
                BUTTON_PIN);
  Serial.printf("last restart: %s\n", resetReason());
  setupLeds();
  button.begin();
  peerLink.begin();
  webBegin(resetReason());
}

void loop() {
  const uint32_t now = millis();

  if (localPress(now)) {
    Serial.printf("[button] P2 pressed%s\n", WiFi.status() == WL_CONNECTED ? "" : " (no WiFi, lost)");
    peerLink.notePress(now);
  }
  peerLink.poll(now);
  const bool live = peerLink.hasState(now);
  publishToWeb({peerLink.view(now), peerLink.rules(), live, live, peerLink.stats()}, now);

  if (frameDue(now)) {
    if (peerLink.hasState(now)) {
      renderGame(peerLink.view(now), kLayout, now, leds, NUM_LEDS);
    } else {
      renderSearching(now, leds, NUM_LEDS);
    }
    FastLED.show();
  }
}

#endif
