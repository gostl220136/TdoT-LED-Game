#pragma once
// =====================================================================
//  VTennis configuration
//  Every number you might need to adapt to your hardware lives here.
//  Both boards use the same file, so change it once and flash both.
// =====================================================================
#include <stdint.h>

// ---------- LED strip (WS2811, 12 V, 3 LEDs per chip) ----------------
// "Pixel" = one WS2811 chip = one group of 3 LEDs. Pixel 0 is the ESP end.
constexpr uint16_t NUM_PIXELS  = 50;   // pixels per strip
constexpr uint16_t CROSS_PIXEL = 25;   // pixel where the two strips cross
constexpr uint8_t  LED_DATA_PIN = 5;   // GPIO wired to the strip's data input
#define LED_COLOR_ORDER RGB            // try BRG or GRB if colours look wrong
constexpr uint8_t  LED_BRIGHTNESS = 150;   // 0..255

// ---------- Button ----------------------------------------------------
// Wire the button between this GPIO and GND (internal pull-up is used).
constexpr uint8_t  BUTTON_PIN  = 4;
constexpr uint32_t DEBOUNCE_MS = 30;

// ---------- Ball --------------------------------------------------------
constexpr uint16_t HIT_WINDOW          = 5;      // last N pixels where a hit counts
constexpr float    BALL_START_SPEED    = 12.0f;  // pixels per second
constexpr float    BALL_SPEEDUP        = 1.12f;  // speed multiplier after each hit
constexpr float    BALL_MAX_SPEED      = 45.0f;  // pixels per second
constexpr uint8_t  CROSS_SWITCH_CHANCE = 50;     // % chance to switch strip at the crossing
constexpr uint8_t  BALL_TRAIL_LENGTH   = 3;      // pixels of fading tail behind the ball

// ---------- Game flow ---------------------------------------------------
constexpr uint8_t  POINTS_TO_WIN  = 5;
constexpr uint32_t SERVE_DELAY_MS = 1000;   // ball waits at the ESP end before it starts
constexpr uint32_t POINT_SHOW_MS  = 1500;   // scorer's strip flashes this long
constexpr uint32_t GAME_OVER_MS   = 4000;   // winner's strip celebrates this long
constexpr uint32_t FLASH_PERIOD_MS = 250;   // on/off time when flashing

// ---------- Colours (R, G, B) -----------------------------------------
// Player 0 stands at the end of the master's strip, player 1 at the slave's.
constexpr uint32_t PLAYER_COLOR[2] = {0x0040FF, 0xFF2000};
constexpr uint32_t BALL_COLOR      = 0xFFFFFF;
constexpr uint8_t  HIT_ZONE_DIM    = 40;    // brightness of the hit zone marker (0..255)

// ---------- Wireless ----------------------------------------------------
// The master opens this network; the slave joins it.
#define WIFI_SSID     "VTennis"
#define WIFI_PASSWORD "vtennis2026"         // at least 8 characters
#define MASTER_IP     192, 168, 4, 1        // default address of the ESP32 access point
constexpr uint16_t UDP_PORT          = 4210;
constexpr uint32_t FRAME_INTERVAL_MS = 20;    // master sends the game state 50x per second
constexpr uint32_t LINK_TIMEOUT_MS   = 1000;  // no message for this long = link lost, game pauses
