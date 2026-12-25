# <b><p align="center">Nästa »  Mini</p></b>

<p align="center">
  A little box that tells you when the next SL (Stockholm Local Transport) departure is leaving.<br>One glance on your way out the door and you'll know if you can stroll or if you need to sprint.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/board-Waveshare%20ESP32--S3--Matrix-4682B4?style=flat-square" />
  <img src="https://img.shields.io/badge/framework-ESP--IDF-E44D26?style=flat-square" />
  <img src="https://img.shields.io/badge/API-SL%20Transport-006AB3?style=flat-square" />
</p>

---

<p align="center">
  <img src="docs/images/product_shot_head_on.png" width="300" alt="Nästa Mini showing next departure" />
</p>

The <i>Nästa Mini</i> built around an ESP32-S3 with an 8×8 RGB LED matrix and a single push button on the back. Run through the setup page once, and from then on it just sits there showing your next departure in a color that does the thinking for you.

| Color | Meaning |
|---|---|
| ![](https://img.shields.io/badge/-green-00cc44?style=flat-square) or ![](https://img.shields.io/badge/-white-ffffff?style=flat-square) |  means relax, take your time
| ![](https://img.shields.io/badge/-orange-ff8800?style=flat-square) | means hurry up
| ![](https://img.shields.io/badge/-red-ff2200?style=flat-square) | means you're already too late


It only shows one direction at a time, but switching is easy: a short press of the button toggles between the two directions (an arrow shows which one). Use one to glance at your own commute out, and the other to keep an eye on when someone else is due to arrive.

Hold the button to open setup: the display fills up from the bottom, and once it's full (about 3 seconds) let go.

## Setup

On first boot, or after holding the button, the box opens its own Wi-Fi network and shows a **setup code** on the display: a white `>`, then four pairs of digits, with a bar at the bottom that is full at the last pair. Those eight digits are the network's password.

1. On your phone, open the Wi-Fi settings and pick the network called `Nasta Mini XXXX http://4.3.2.1` (`XXXX` changes every time).
2. Type the eight digits from the display.
3. The setup page opens by itself. If it doesn't, open `http://4.3.2.1` in a browser.

The page walks you through it:

- **Wi-Fi**: pick your network from the list, type the password, and test it. The page tells you if the password is wrong or the network can't be found, before anything is saved.
- **Stop**: search for your stop by name. The first time, the box downloads SL's list of stops (a few seconds). **Refresh stop list** gets a new one later, if a new stop is missing.
- **Direction**: the box looks up the next departures, so you choose by destination ("towards Slussen") instead of "direction 1".
- **Walk time**: how many minutes it takes you to get to the stop. The page shows the colours you'll see.
- **Advanced**: transport filter (any, metro, train, bus, tram), brightness, rotation and night mode. Brightness and rotation show on the box right away.

Setup networks use WPA3, so your phone needs to support it (most phones from 2019 on do). After three wrong codes the setup network closes; hold the button again to get a new code.

A short press while in setup cancels it. If the box already has settings, setup also closes by itself after 10 minutes without use. Without settings it stays open until you've finished.

The setup page also has **Diagnostics** (a log you can copy or download when asking for help; it never contains passwords) and **Erase everything**.

## Display states

The matrix talks to you in colour and the occasional symbol. Here's the full vocabulary:

| &nbsp; | State | Meaning |
|:---:|---|---|
| ![](https://placehold.co/14x14/dddddd/dddddd.png) | Boot animation | Starting up |
| ![](https://placehold.co/14x14/ff2200/ff2200.png)![](https://placehold.co/14x14/ff8800/ff8800.png)![](https://placehold.co/14x14/ffdd00/ffdd00.png)![](https://placehold.co/14x14/00cc44/00cc44.png)![](https://placehold.co/14x14/0066ff/0066ff.png)![](https://placehold.co/14x14/9900cc/9900cc.png) | Colour wheel | Connecting to Wi-Fi |
| ![](https://placehold.co/14x14/33bb55/33bb55.png) | Green "OK" | Connected, waiting for the first data |
| ![](https://placehold.co/14x14/ff0000/ff0000.png)![](https://placehold.co/14x14/ff3300/ff3300.png)![](https://placehold.co/14x14/ff8800/ff8800.png)![](https://placehold.co/14x14/aacc00/aacc00.png)![](https://placehold.co/14x14/00cc44/00cc44.png)![](https://placehold.co/14x14/dddddd/dddddd.png) | Colour ramp | Departure in N minutes. Colour reflects urgency |
| ![](https://placehold.co/14x14/0066ff/0066ff.png) | Blue Z z | No departures right now. Nothing is wrong |
| ![](https://placehold.co/14x14/ffcc00/ffcc00.png) | Yellow `?`, then `WI` `FI` or `SL` | A problem for the last 1 to 10 minutes. It usually fixes itself |
| ![](https://placehold.co/14x14/ff2200/ff2200.png) | Red `x`, then `NO` `WI` `FI` or `NO` `SL` | Down for over 10 minutes |
| ![](https://placehold.co/14x14/ff2200/ff2200.png) | Red `!` that hops | Open setup; the setup page says why |
| ![](https://placehold.co/14x14/33bb55/33bb55.png) | Green check | A problem just cleared |
| ![](https://placehold.co/14x14/dddddd/dddddd.png) | White `>` and digit pairs | Setup mode: the setup code |
| ![](https://placehold.co/14x14/888888/888888.png) | Pulsing white | Setup mode, starting up |

`WI FI` means the box can't reach your Wi-Fi; `SL` means it has Wi-Fi but no departure data (internet or SL). The box counts the minutes down itself, from the exact departure time SL sends. A number is only shown while it has heard from SL within the last minute.

**Night mode** (on from the start, can be turned off in setup): between sunset and sunrise in Stockholm the display is as dim as it can be, and the numbers are red.

### Error codes

On a problem, a short press shows a two-digit code for 3 seconds. The first digit is the area:

| Code | Meaning |
|---|---|
| 11 / 12 / 13 | Wi-Fi: router not found / signal lost / connection failed |
| 21 / 22 / 23 | Internet: name lookup failed / can't connect / timeout |
| 31 / 32 / 33 / 34 | SL: server error / too many requests / unreadable data / response too large |
| 41 / 42 / 43 | Settings: Wi-Fi password rejected / network never found / stop not found |
| 51 / 52 / 53 | Device: out of memory / storage failure / repeated restarts |

The box never gives up on Wi-Fi by itself: if the router is off, it keeps trying (more slowly over time) and picks up again when it's back.

## Hardware

<img src="docs/images/product_shot_side.png" width="260" align="right" alt="Nästa Mini mounted on a wall" />

Built and tested on the [Waveshare ESP32-S3-Matrix](https://www.waveshare.com/esp32-s3-matrix.htm) development board, which already packages the ESP32-S3 and the 8×8 RGB LED matrix together. The only thing added on afterward is a push button on the back.

- **MCU**: ESP32-S3
- **Display**: 8×8 RGB LED matrix
- **Input**: one push button

The electronics lives inside a two-part 3D printed case. Print files are in [hardware/3d-print/](hardware/3d-print/):

- [`front_v.1.0.3mf`](hardware/3d-print/front_v.1.0.3mf)
- [`back_v.1.0.3mf`](hardware/3d-print/back_v.1.0.3mf)

## API

Departures come from the [SL Transport API](https://www.trafiklab.se/sv/api/our-apis/sl/transport/), polled every 20 seconds. Between replies the box counts down from SL's departure times.

This product is based on information retrieved from [Trafiklab.se](https://www.trafiklab.se/).

## Building

Tested with ESP-IDF `v5.5.4` for target `esp32s3`.

Open an ESP-IDF shell and build/flash like you would any other ESP-IDF project:

```sh
idf.py set-target esp32s3
idf.py build
idf.py -p <PORT> flash monitor
```

Updating a box from an older version: flash over USB as above. The settings are kept. Don't run `erase-flash`, which wipes them.

Host tests (no board needed):

```sh
cmake -S test -B test/build -G Ninja
cmake --build test/build
ctest --test-dir test/build --output-on-failure
```

Thanks for reading, now go catch your ride!

## License
This repository is source-available, not open source. See [LICENSE](LICENSE) for the governing terms.

Third-party software notices live in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
