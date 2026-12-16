# VTennis - TdoT Game

A one-dimensional tennis game on two LED strips laid out as an X, driven by
two ESP32 boards that talk over Wi-Fi.

```
 ESP (master)                 Player 1
      \                        /
       \                      /
        \                    /
         \                  /
          ------ X ------         <- strips cross at CROSS_PIXEL (25)
         /                  \
        /                    \
       /                      \
 ESP (slave)                  Player 0
```

Each board drives one strip. Pixel 0 is at the ESP end, the last pixel at
the player end. Player 0 stands at the end of the master's strip, player 1 at
the end of the slave's strip.

## How the game plays

1. The strips "breathe" in the players' colours. Either button starts a game.
2. The ball waits blinking at the ESP end of a random strip, then runs towards
   the players.
3. Each time the ball passes the crossing it switches to the other strip with
   a 50 % chance, keeping its direction.
4. At the ESP end the ball bounces back on its own.
5. At the player end, press your button while the ball is in the last 5 pixels
   (the dimly lit hit zone). The ball bounces back a bit faster.
6. If the ball runs off your end, the other player scores and their strip
   flashes. First to 5 points wins and gets a rainbow; then back to step 1.
7. If the boards lose their connection, the game freezes and the first pixels
   blink red until the link is back.

## Hardware

| Part | Per board |
|------|-----------|
| ESP32 dev board (`esp32dev`) | 1 |
| WS2811 strip, 12 V, 3 LEDs per chip, 50 chips | 1 |
| Push button | 1 |
| 12 V power supply for the strip | 1 |

Wiring per board (pins can be changed in `include/config.h`):

| From | To |
|------|----|
| ESP32 GPIO 5 | strip data in (DI) |
| ESP32 GND | strip GND **and** 12 V supply GND (common ground is required) |
| 12 V supply + | strip 12 V |
| Button | ESP32 GPIO 4 and GND (internal pull-up, no resistor needed) |

The ESP32 sends a 3.3 V data signal. Most WS2811 strips accept it over a short
wire. If the strip flickers or shows random colours, add a level shifter
(e.g. 74AHCT125) or a short first pixel near the ESP.

## Settings

Everything you may need to adapt is in [`include/config.h`](include/config.h):
strip length, crossing pixel, pins, colour order, hit window, ball speeds,
crossing chance, points to win, timings, colours, Wi-Fi name and password.
Change it once and flash both boards.

## Building and flashing (PlatformIO)

```sh
pio run -e master -t upload   # board that opens the Wi-Fi
pio run -e slave  -t upload   # the other board
pio device monitor            # serial log at 115200 baud
```

Game logic tests run on your PC without hardware:

```sh
pio test -e native
```

## Code layout

| Path | What it does |
|------|--------------|
| `include/config.h` | All tunable constants |
| `lib/VTennisCore/src/game.*` | Game rules (pure C++, unit tested) |
| `lib/VTennisCore/src/protocol.h` | UDP message formats |
| `src/main.cpp` | Master and slave main loops (picked by build env) |
| `src/net.*` | Wi-Fi access point / client and UDP |
| `src/leds.*` | Drawing a strip with FastLED |
| `src/button.*` | Debounced button |
| `test/test_game/` | Unit tests for the game rules |

## How the boards talk

- The master opens the access point `VTennis` and runs the whole game.
- The slave joins it and sends a status packet 50 times a second. That packet
  carries a press counter that only goes up, so a lost packet never loses a
  button press.
- The master answers 50 times a second with a frame: phase, which strip the
  ball is on, its position and direction, the score. The slave just draws it.
- No packet for 1 s means the link is down: the master pauses the game.
