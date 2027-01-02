One unified firmware for your entire DIY sim rig (`v0.11.0-beta.4` pre-release) — steering wheel buttons, encoders, rotary switches, universal H/Sequential shifters, **load-cell / Hall / pot pedals (ported from HeelToe)**, handbrakes, and **dormant-until-enabled Active Racecar Force Feedback** on ESP32-S3.

### What's New in `v0.11.0-beta.4`
- **One Single Firmware Per Board (No Separate FFB Flash Toggle!)**: Every feature stays completely dormant (`0%` CPU, `0` pins reserved) until assigned in the configurator. Plug multiple FlatShift boards side by side (e.g., Pro Micro **Pedals** + ESP32-S3 **Active FFB Shifter** + ESP32-C3 **Wheel**), name each board in Settings, or mix multiple functions on a single controller.
- **Load-Cell (`HX711`), Hall & Pot Pedals (`CONTROL_PEDAL`, all boards including Pro Micro)**: Non-blocking 24-bit HX711 with fast AVR port I/O, stuck-sensor auto-recovery, glitch spike rejection, adaptive steady-hold/fast-stab smoothing, auto-zero drift compensation, 6 hydraulic/progressive/S-curve shapes, and 1-click **Set rest (0%) / Set max (100%)**.
- **Dormant-Until-Enabled Active Racecar FFB (Single `flatshift-esp32s3.bin`)**: Zero pins reserved and zero Core 0 task running until you enable **Active FFB Shifter** in Settings. Delivers 4 car-feel profiles (City Daily, Sports, Racecar Dogbox *THONK*, ETS2 Truck), clutch lockout + 40 Hz gear grind + active kick-out, WOT exit lock, strict zero-fighting X-axis cutout (`|Y| > 5°`), and PLA-safe thermal stall tapering (`38%` default cap, `92%` short bursts).
- **Hardware-Only Rig Link (`TX → RX`, Zero PC Software)**: Enable **Hardware Rig Link (TX)** on your Pedal board and run 2 wires (`TX + GND`) to your ESP32-S3 FFB Shifter's `GPIO 17 (RX)` for instant hardware-only Clutch Lockout & WOT Exit Lock in every game!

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
