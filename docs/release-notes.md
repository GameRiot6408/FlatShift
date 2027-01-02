Universal H-Pattern, Sequential, & Active Force-Feedback Shifter support (`v0.11.0-beta.3` pre-release) alongside steering wheel buttons, encoders, rotary switches, toggles, D-pads, pots, paddles, joysticks, and analog handbrakes — all on one controller.

### What's New in `v0.11.0-beta.3`
- **Active Racecar Force-Feedback Shifter Engine (`flatshift-esp32s3-ffb.bin`, opt-in toggle in configurator)**:
  - Runs at **1 kHz on Core 0** of ESP32-S3 with dual AS5600 12-bit magnetic encoders (`I²C0`/`I²C1`, 8.0:1 herringbone ratio → zero homing switches) and dual BTS7960 43A H-bridges (20 kHz silent PWM).
  - **4 Car-Feel Profiles**: City Daily (light damped stop), Sports Car, **Racecar Dogbox (steep breakaway + active over-center *THONK* slam)**, and ETS2/ATS Truck (diesel idle rumble + 25 ms pneumatic range-latch kick).
  - **Real Gearbox Telemetry Physics (`sim` command over USB or `UART1 GPIO 17/18`)**: Clutch lockout + HID gear suppression, 40 Hz gear grinding, velocity-based synchro drag, engine-load exit lock, active missed-shift kick-out, strict **zero-fighting X-axis cutout inside gear lanes (`|Y| > 5°`)**, and **PLA-safe 2.5 s stall thermal taper** (`38%` default continuous cap, `92%` short racecar bursts).
  - **Zero Overhead on Standard Boards**: Compiled behind `FLATSHIFT_FFB=1` only for `flatshift-esp32s3-ffb.bin` — Pro Micro, RP2040, and non-FFB ESP32 builds remain 100% untouched.
- **Self-Describing Firmware UI Schema (`schema` command, `PROGMEM`-only)**: Automatically renders all FFB sliders, profiles, toggles, and future firmware features in the configurator without web edits.
- **Universal Passive Shifters (`shifter_xy` & `shifter_btn`)**: 2-axis linear Hall (`SS49E`) / pot or switch/Hall-per-gear shifters, 4+R to 12+R layouts, Push-Down Layer 2 double gears (G29 Reverse & ETS2 16-Gear hands-free latch), and H ↔ Sequential mode.

| Board | File |
|---|---|
| ESP32-S3 **Active Force Feedback** | `flatshift-esp32s3-ffb.bin` |
| ESP32-C3 (Super Mini) | `flatshift-esp32c3.bin` |
| ESP32-C6 | `flatshift-esp32c6.bin` |
| ESP32 | `flatshift-esp32.bin` |
| ESP32-S3 | `flatshift-esp32s3.bin` |
| ESP32-S2 | `flatshift-esp32s2.bin` |
| Pico, Pico 2 | `flatshift-rp2040.uf2`, `flatshift-rp2350.uf2` |
| Pro Micro 5 V, 3.3 V | `flatshift-atmega32u4-16mhz.hex`, `flatshift-atmega32u4-8mhz.hex` |

With other flashing tools, write the ESP32 files at address `0x0`.
