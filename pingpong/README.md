# LED Table Tennis

Two ESP32s and two LED strips laid as the diagonals of a table tennis table.
A light is the ball; each player hits it back with a button once it reaches
the last few LEDs at their end. At the crossing in the middle the ball may jump
onto the other strip and arrive at the other corner.

## Layout

```
                 Player 1 (blue): master's button
   ┌────────────────────────────────────────────────┐
   │ [MASTER] LED 0 ●                   ● strip 1    │
   │                  ╲               ╱              │
   │                    ╲ strip 0   ╱                │
   │                      ╲       ╱                  │
   │                         ╳     ← crossing: the ball may switch strips
   │                      ╱       ╲                  │
   │                    ╱           ╲                │
   │  [SLAVE] LED 0 ●                   ● strip 0    │
   └────────────────────────────────────────────────┘
                 Player 2 (red): slave's button
```

- **Master** (env `master`): sits at Player 1's end with strip 0, opens the
  WiFi `LED-Tennis`, runs the whole game and draws strip 0.
- **Slave** (env `slave`): sits at Player 2's end with strip 1, joins the WiFi,
  sends its button presses and draws strip 1 from what the master sends.
- Both strips need the same LED count, and they must cross at their middle LED.

If an ESP sits at the far end of its strip instead, add
`-D LED0_AT_PLAYER=1` (master) or `-D LED0_AT_PLAYER=0` (slave) to that env's
`build_flags`.

## Wiring (each ESP)

| What | Default | Setting |
| --- | --- | --- |
| LED strip data | GPIO 22, WS2811, GRB | `LED_PIN`, `LED_CHIPSET`, `LED_COLOR_ORDER` |
| LEDs per strip | 50 | `NUM_LEDS` |
| Button | GPIO 0, the on-board **BOOT** button | `BUTTON_PIN` |

For a real button, wire it between a GPIO and GND (the internal pull-up is
used) and set `BUTTON_PIN`, e.g. `-D BUTTON_PIN=27`. All settings live in
[include/config.h](include/config.h).

## Flash

```sh
pio run -e master -t upload -t monitor   # ESP at Player 1's end
pio run -e slave  -t upload -t monitor   # ESP at Player 2's end
pio run -e solo   -t upload -t monitor   # one ESP alone against a bot
pio test -e native                       # game logic tests on the PC
```

`platformio.ini` pins `master` and `slave` to two USB sockets of one laptop
(`upload_port`). On another computer, change those lines or pass
`--upload-port /dev/ttyUSB0`. Check which board is which with
`esptool.py --port /dev/ttyUSB0 read_mac`.

The slave's carrier board keeps GPIO 2 high, which stops the ESP from being
flashed: take the slave ESP off its carrier board to upload, then put it back.

`solo` is for testing with one ESP and one strip: you are Player 1 on the BOOT
button, a bot plays Player 2 (and misses now and then), and the ball shows on
your strip whichever diagonal it is on.

## Playing

1. Power both ESPs. The master breathes purple until the slave joins; the
   slave sweeps an orange dot until it finds the master.
2. The server's end pulses and the ball blinks there. The server presses to
   serve.
3. The ball flies to the other end. Press while it is in your **hit zone** (the
   faint glow in your color, the last 6 LEDs) to send it back.
   - Each return is 8 % faster. A hit in the last 2 LEDs is a **smash**: 25 % faster again.
   - Press too early and your zone goes dark: the button is locked for 0.4 s,
     so mashing the button does not work.
   - Miss it and your opponent scores.
4. At the crossing the ball switches to the other strip 35 % of the time and
   keeps flying towards the same player, ending up at their other corner.
5. Table tennis rules: 11 points, win by 2, the serve changes every 2 points
   (every point from 10:10).

| On the strip | Meaning |
| --- | --- |
| Purple breathing (master) | Waiting for the slave to connect |
| Orange dot sweeping (slave) | Looking for the master |
| White dot with a colored tail | The ball; the tail has the color of whoever hit it |
| Faint blue / red at the ends | Hit zones |
| Your zone dark | You pressed too early; wait a moment |
| Faint white in the middle | The crossing; it flashes when the ball switches |
| Whole strip flashes a color | That player scored |
| Bars from each end | The score; every 5th point is white |
| Waves in one color | That player won; after 3 s the final score shows and any press starts a new game |

## Web page

Each ESP serves a scoreboard, from the point of view of the player at that
board. Connect a phone or a computer to the WiFi `LED-Tennis` (password
`pingpong42`) and open:

- Player 1 (master): http://192.168.4.1
- Player 2 (slave): http://192.168.4.2

It shows the score (you : opponent), who serves, what is happening ("Ball
coming to you!", "Too early", deuce, game point...), the game rules and the
board's details. Wide screens open a full-screen scoreboard for a big display;
phones get the score with the details below. The button in the top-right
switches between the two, and `?view=board` (e.g. `http://192.168.4.1/?view=board`)
always opens the scoreboard. The page has a black background for OLED screens
and shifts slightly once a minute against burn-in.

## Serial monitor

`pio device monitor -e master` (or `-e slave`) shows what happens: every serve,
hit (with the ball's LED position and speed), early press, strip switch, point,
win, connection change, and at startup the reason the board last restarted (a
`BROWNOUT` means the power supply dipped). Type `p` to press that board's
button from the computer.

Every 3 s both boards print a `[link]` line, also shown on the web page under
"This board": the slave reports how many game updates per second arrive, how
many get lost, the longest gap and how late they are; the master reports the
round trip to the slave. A healthy link: about 50 updates/s, 0–2 % lost, gaps
under 60 ms, round trip under 20 ms. If the slave lags, check these first: bad
numbers point to the WiFi or the power supply, not the game.

## Tuning

These go in `include/config.h` or as `-D` flags. Only the master runs the game,
so gameplay values matter on the master only.

| Setting | Default | |
| --- | --- | --- |
| `HIT_ZONE_LEDS` | 6 | The ball can be hit in the last N LEDs |
| `SMASH_ZONE_LEDS` | 2 | A hit in the last N LEDs is a smash |
| `SERVE_CROSS_MS` | 2200 | Time a serve takes to cross the table |
| `FASTEST_CROSS_MS` | 800 | Top speed |
| `SPEED_UP_PER_HIT` | 1.08 | Speed factor per return |
| `SWITCH_CHANCE_PERCENT` | 35 | Chance of switching strips at the crossing |
| `WHIFF_LOCKOUT_MS` | 400 | Button lock after pressing too early |
| `POINTS_TO_WIN` | 11 | |
| `LED_BRIGHTNESS` / `LED_MAX_MILLIAMPS` | 64 (25 %) / 1000 | Overall brightness and power cap |
| `WIFI_SSID` / `WIFI_PASSWORD` | `LED-Tennis` / `pingpong42` | Must match on both boards |

## How it works

- `lib/game/`: the game itself (ball, hit zones, crossing, scoring, serve
  order). Plain C++ with no Arduino code, so it is unit-tested on the PC in
  `test/test_game/`.
- `src/net.cpp`: the master opens a WiFi access point; the slave joins it.
  They talk over UDP port 4210:
  - the master sends the complete game state to the slave 50 times a second,
    and the slave keeps the ball moving smoothly between packets;
  - the slave sends a heartbeat every 100 ms and its total press count, three
    times right after each press, so a lost packet loses no press and a repeat
    adds none.
  - If the slave goes quiet for 1.5 s the master pauses; the point is replayed
    when it returns.
  - If the master goes quiet for 3 s, the slave joins the WiFi again.
  - Every state carries the master's clock, so the slave draws the ball where
    it is on the master right now, even when a packet arrives late.
- `src/render.cpp`: draws one strip from the game state.
- `src/web.cpp`, `src/web_page.h`: the web page and its `/api/state` JSON,
  served from a separate task so the game never waits for a phone.
- `src/main.cpp`: wires it together for the master, slave and solo builds.
