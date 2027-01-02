Universal H-Pattern & Sequential Shifter support (`v0.11.0-beta.2` pre-release) alongside steering wheel buttons, encoders, rotary switches, toggles, D-pads, pots, paddles, joysticks, and analog handbrakes — all on one controller.

### What's New in `v0.11.0-beta.2`
- **Self-Describing Firmware UI Schema (`schema` command, `PROGMEM`-only)**: Firmware now declares its settings (`sdef`), supported control types (`cdefs`), and future custom control definitions (`cdef`, IDs `10..31` with dropdowns, toggles, sliders, and generic learners) directly from Flash (`0` hot-loop CPU cycles, `1` byte RAM). Future firmware features automatically appear in the online configurator without updating the web app, while older `v0.10.0` boards remain 100% compatible.
- **2-Axis Analog Shifters (`shifter_xy`)**: Works with linear Hall sensors (`SS49E`, including compact 1-magnet coaxial edge-rocking rigs) or potentiometers for any 4+R, 5+R, 6+R, 7+R, or up to 12+R gate layout (`2..6` columns).
- **Switch / Hall-per-Gear Shifters (`shifter_btn`)**: Works with microswitches, `A3144` digital Hall sensors, or `74HC165` shift-register inputs (`2..10` gates).
- **Push-Down Double Gears (G29 & ETS2 16-Gear Ready)**:
  - **Off** (standard gears)
  - **G29 Reverse Only** (push down on the last gear for Reverse)
  - **Double All Gears** (push-down doubles every gate — e.g., 7+R becomes 14+2R)
  - **Double + Hold Latch (Hands-Free)** — press down once while entering a gear and it stays on the high/pushed-down gear until you return to Neutral, even if you release vertical pressure!
- **Hardware or Software Sequential Mode**: Auto-switch H ↔ Sequential using an optional switch, `A3144`, or `SS49E` sensor — or toggle Sequential straight from the online setup page with zero extra hardware.
- **Full Per-Shifter Customization**: Live 2D H-Gate Grid + moving stick crosshair in the online setup page, configurable Engagement Threshold, Push-Down Mode, Hold vs. Tap pulse output, Swap Sequential Direction, and simultaneous Shifter + Analog Handbrake on a single Pro Micro / RP2040 / ESP32.

**Pre-release notice:** Published as a Beta pre-release for real-hardware testing alongside Stable `v0.10.0`. Config version bumped to `3` (protocol `3`, `schema: 1`).

The easiest way to flash & configure is the [online setup page](https://gameriot6408.github.io/FlatShift/): it picks the right file for your board.

| Board | File |
|---|---|
| ESP32-C3 (Super Mini) | `flatshift-esp32c3.bin` |
| ESP32-C6 | `flatshift-esp32c6.bin` |
| ESP32 | `flatshift-esp32.bin` |
| ESP32-S3 | `flatshift-esp32s3.bin` |
| ESP32-S2 | `flatshift-esp32s2.bin` |
| Pico, Pico 2 | `flatshift-rp2040.uf2`, `flatshift-rp2350.uf2` |
| Pro Micro 5 V, 3.3 V | `flatshift-atmega32u4-16mhz.hex`, `flatshift-atmega32u4-8mhz.hex` |

With other flashing tools, write the ESP32 files at address `0x0`.
