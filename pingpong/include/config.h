// Settings for both ESPs. Every value can be overridden per board with a
// `-D NAME=value` line in that environment's build_flags in platformio.ini.
#pragma once

// ---------------------------------------------------------------- role ----
// IS_MASTER is set by the PlatformIO environment: master=1, slave=0.
#ifndef IS_MASTER
#define IS_MASTER 1
#endif

// SOLO_MODE=1 (env:solo): one ESP, one strip. The master plays Player 1 and a
// bot plays Player 2, and the ball shows on this strip whichever diagonal it
// is on. For testing without the second ESP.
#ifndef SOLO_MODE
#define SOLO_MODE 0
#endif

// ------------------------------------------------------------- players ----
// Player 1 (blue) plays at the master's end, Player 2 (red) at the slave's.
#define MASTER_PLAYER 0
#define SLAVE_PLAYER 1
#define LOCAL_PLAYER (IS_MASTER ? MASTER_PLAYER : SLAVE_PLAYER)

// The player whose end of THIS strip has LED #0 (the data input, where the
// ESP is). By default each ESP sits at its own player's end. If an ESP sits
// at the far end of its strip, set this to the other player for that board.
#ifndef LED0_AT_PLAYER
#define LED0_AT_PLAYER LOCAL_PLAYER
#endif

// ----------------------------------------------------------- LED strip ----
// Taken from the earlier strip test (dev/school/27/syt_ws): WS2811, GRB, GPIO 22.
#ifndef LED_PIN
#define LED_PIN 22
#endif
#ifndef NUM_LEDS
#define NUM_LEDS 50  // LEDs on one strip; both strips should be the same
#endif
#ifndef LED_CHIPSET
#define LED_CHIPSET WS2811
#endif
#ifndef LED_COLOR_ORDER
#define LED_COLOR_ORDER GRB
#endif
#ifndef LED_BRIGHTNESS
#define LED_BRIGHTNESS 64  // 0..255, 64 = 25 %
#endif
#ifndef LED_VOLTS
#define LED_VOLTS 5
#endif
#ifndef LED_MAX_MILLIAMPS
#define LED_MAX_MILLIAMPS 1000  // FastLED dims the strip to stay below this
#endif

// -------------------------------------------------------------- button ----
// GPIO 0 is the BOOT button on ESP32 dev boards, so the game is playable
// without wiring anything. For a real button: wire it from a GPIO to GND
// (the internal pull-up is used) and set BUTTON_PIN, e.g. 25 or 27.
#ifndef BUTTON_PIN
#define BUTTON_PIN 0
#endif
#ifndef BUTTON_DEBOUNCE_MS
#define BUTTON_DEBOUNCE_MS 30
#endif

// ---------------------------------------------------------------- WiFi ----
// The master opens this network; the slave joins it. WPA2 needs 8+ characters.
#ifndef WIFI_SSID
#define WIFI_SSID "LED-Tennis"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "pingpong42"
#endif
#ifndef WIFI_CHANNEL
#define WIFI_CHANNEL 6
#endif
#define MASTER_IP_BYTES 192, 168, 4, 1     // Player 1's web page: http://192.168.4.1
#define SLAVE_IP_BYTES 192, 168, 4, 2      // Player 2's web page: http://192.168.4.2
#define DHCP_FIRST_IP_BYTES 192, 168, 4, 10  // phones get .10 and up
#define WIFI_MAX_CLIENTS 4                  // the slave + 3 phones
#ifndef UDP_PORT
#define UDP_PORT 4210
#endif

// -------------------------------------------------------------- timing ----
#define STATE_INTERVAL_MS 20      // master -> slave game state, 50 per second
#define HEARTBEAT_INTERVAL_MS 100 // slave -> master "I'm here" + press counter
#define PEER_TIMEOUT_MS 1500      // the master pauses after this much silence
#define STATE_TIMEOUT_MS 1000     // the slave shows "searching" after this
#define FRAME_INTERVAL_MS 10      // LED refresh, 100 frames per second

// ------------------------------------------------------------ gameplay ----
// Only the master runs the game, so these matter on the master only.
#ifndef HIT_ZONE_LEDS
#define HIT_ZONE_LEDS 6           // the ball must be hit in the last N LEDs
#endif
#ifndef SMASH_ZONE_LEDS
#define SMASH_ZONE_LEDS 2         // a hit in the last N LEDs returns faster
#endif
#ifndef SERVE_CROSS_MS
#define SERVE_CROSS_MS 2200       // a serve takes this long to cross the table
#endif
#ifndef FASTEST_CROSS_MS
#define FASTEST_CROSS_MS 800      // top speed
#endif
#ifndef SPEED_UP_PER_HIT
#define SPEED_UP_PER_HIT 1.08f
#endif
#ifndef SMASH_BOOST
#define SMASH_BOOST 1.25f
#endif
#ifndef SWITCH_CHANCE_PERCENT
#define SWITCH_CHANCE_PERCENT 35  // chance the ball changes strips at the center
#endif
#ifndef WHIFF_LOCKOUT_MS
#define WHIFF_LOCKOUT_MS 400      // pressing too early locks the button this long
#endif
#ifndef POINTS_TO_WIN
#define POINTS_TO_WIN 11
#endif
