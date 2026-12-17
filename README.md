# Aero Combat ADV — M5Stack Cardputer ADV game

A compact 3D arcade flight-combat simulator targeting the M5Stack Cardputer ADV (ESP32-S3, 240×135 ST7789 display) and the M5Launcher SD-card app workflow.

## Build target

- PlatformIO environment: `cardputer-adv`
- Board target: `esp32-s3-devkitc-1` (ESP32-S3)
- Framework: Arduino + M5Cardputer
- Device display and keyboard: M5Cardputer library (Cardputer + Cardputer ADV compatible)

Build with `pio run -e cardputer-adv`. The app image is `.pio/build/cardputer-adv/firmware.bin`. Copy that app image to a FAT32 SD card, then use M5Launcher → SD → select `firmware.bin` → Install.

**Build status in this delivery:** the source targets the documented ADV-compatible API, but the environment used to prepare this folder did not include PlatformIO/ESP-IDF or an Xtensa compiler and could not reach package servers. No flashable ESP32 `.bin` was produced or validated here. Do not rename the source archive or screenshots to `.bin`.

## Controls

| Key | Action |
|---|---|
| W / S | Throttle up / down |
| A / D | Roll left / right |
| I / K | Pitch up / down |
| J / L | Yaw left / right |
| G | Landing gear toggle |
| F | Flaps toggle |
| X | Switch missile seeker: IR / RADAR |
| SPACE | Fire selected missile |
| C | Dispense chaff |
| V | Switch camera: chase / cockpit / orbit |
| M / Backspace (Fn+backtick for Esc) | Open / close mission menu |
| ENTER | Confirm menu selection |
| , / . | Previous / next menu item |

## Features implemented in source

- Low-poly perspective 3D world and aircraft with three camera views.
- Procedurally varied terrain, a large grid city, a full airport with taxiways, and a short urban runway at the edge of downtown.
- Player aircraft selection across US, Russian, Swedish, French and European aircraft families.
- Arcade flight dynamics: lift, drag, speed, stall tendency, pitch/roll/yaw response, landing gear and flaps, plus landing scoring on the city runway or main airport runway.
- AI combat aircraft with difficulty settings, plus civilian airliners with landing gear and flap animations.
- IR and radar missile modes, target lock, chaff decoys, threat markers and a compact corner radar.
- Free Flight, Combat and Intercept modes, with menu-driven aircraft and difficulty selection.

This is an intentionally stylized, small-screen 3D game, not a full-fidelity PC simulator. The Cardputer ADV's 240×135 display and ESP32-S3 performance budget require simplified models and simulation.
