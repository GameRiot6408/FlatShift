Encoders, 6 and 12 position switches, toggles, D-pads, pots, paddles and joysticks. Add one on the setup page by moving it. Up to 60 buttons, a D-pad and 8 axes, from 8 shift registers and the board's own pins.

**Updating from 0.9:** hold a button again so it finds the pins, then remove FlatShift from your PC's Bluetooth list and pair it again. The controller layout changed.

**Early release.** Tested on a computer against simulated wiring, not yet confirmed on real boards.

The easiest way to install on an ESP32 is the [setup page](https://gameriot6408.github.io/FlatShift/): it picks the right file for you.

| Board | File |
|---|---|
| ESP32-C3 (Super Mini) | `flatshift-esp32c3.bin` |
| ESP32-C6 | `flatshift-esp32c6.bin` |
| ESP32 | `flatshift-esp32.bin` |
| ESP32-S3 | `flatshift-esp32s3.bin` |
| ESP32-S2 | `flatshift-esp32s2.bin` |
| Pico, Pico 2 | `flatshift-rp2040.uf2`, `flatshift-rp2350.uf2` |
| Pro Micro 5 V, 3.3 V | `flatshift-atmega32u4-16mhz.hex`, `flatshift-atmega32u4-8mhz.hex` |

With other flashing tools, write the ESP32 files at address 0x0.
