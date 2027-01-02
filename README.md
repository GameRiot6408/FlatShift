<div align="center">

<img src="app/icons/icon.svg" width="84" alt="">

# FlatShift

**One unified, dormant-until-assigned firmware & web configurator for DIY sim racing wheels, load-cell/Hall pedals, H/Sequential shifters, and active force-feedback shifters.**

[![Web Configurator](https://img.shields.io/badge/Setup_Page-Open_in_Browser-E8C37A?labelColor=26292F)](https://gameriot6408.github.io/FlatShift/)
[![Release](https://img.shields.io/github/v/release/GameRiot6408/FlatShift?include_prereleases&color=3FB27F&labelColor=26292F)](https://github.com/GameRiot6408/FlatShift/releases)
[![CI](https://img.shields.io/github/actions/workflow/status/GameRiot6408/FlatShift/ci.yml?label=CI&labelColor=26292F)](https://github.com/GameRiot6408/FlatShift/actions)
[![License: GPL v3](https://img.shields.io/badge/licence-GPL_v3-C9CDD3?labelColor=26292F)](LICENSE)

![The setup page with several buttons lit at once](docs/img/page.png)

</div>

FlatShift turns any ESP32, RP2040/RP2350, or Pro Micro (`ATmega32U4`) into a rock-solid **USB** or **Bluetooth LE** sim racing controller — whether you want **one dedicated board per peripheral** (e.g., an ESP32-S3 shifter + Pro Micro pedals + ESP32-C3 wireless wheel side by side) or **everything combined on a single microcontroller**.

- **One binary per board, zero bloat while idle.** Nothing runs and zero pins are reserved until you assign hardware in the configurator.
- **Self-describing firmware UI (`schema`).** New firmware features and sliders appear in the configurator automatically without needing a web-app update.
- **Auto-wired by moving it.** Press **Add a control**, move a pedal, switch, encoder, or shifter, and FlatShift finds its pins, range, and order by itself.
- **Works standalone or inside [OpenFFBridge](https://github.com/GameRiot6408/OpenFFBridge).** Install the FlatShift Configurator offline directly from OpenFFBridge's **Addons** tab, and let OpenFFBridge stream live game telemetry to your Active FFB shifter with zero SimHub required.

**[Open the setup page](https://gameriot6408.github.io/FlatShift/)** in Chrome or Edge to flash (Stable or Beta) and configure your boards.

---

## What you can connect

| Control | Wires | What the game sees |
|---|---|---|
| **Load-cell Pedal (`HX711`)** | 2 digital pins (`DT`, `SCK`) | 24-bit brake/throttle/clutch axis with glitch-spike rejection, adaptive steady-hold/fast-stab filtering, auto-zero drift trim, 6 curves (Linear, Soft, Hydraulic, Trail-brake, Quick bite, S-curve), live **Set rest (0%)** (`tare`) & **Set max (100%)** |
| **Hall / Pot Pedal & Handbrake** | 1 analog pin | High-resolution axis with the same 6 curves, adaptive smoothing, dead zone, and Role (`Throttle`, `Brake`, `Clutch`, `Handbrake`) |
| **Active Force-Feedback Shifter** *(ESP32-S3)* | Dual BTS7960 43A + Dual AS5600 I²C + Push-down switch | 1 kHz Core-0 dual-775 FFB engine (4 car feels: City Daily, Sports, Racecar Dogbox *Thonk*, ETS2 Truck), Clutch Lockout + 40 Hz gear grind + missed-shift kickout, WOT exit lock, PLA-safe thermal stall taper, H-Pattern 7+R ↔ Active Sequential, and hands-free Layer 2 push-down latch |
| **Passive H / Sequential Shifter (2-axis Hall/pot)** | 2 analog pins (`SS49E` or pots) + optional push-down & mode sensors | 4 to 12+ H-pattern gates, G29 Reverse or ETS2 double-gears with hands-free latch, and separate Sequential Up/Down outputs |
| **Passive H / Sequential Shifter (switches / `A3144`)** | 2 to 10 switch, Hall, or `74HC165` inputs + optional modifiers | Customizable H-pattern, misshift settle filter, push-down double layer, and hardware/software Sequential mode |
| **Button / Toggle / D-Pad (5-way)** | `74HC165` inputs or GPIO pins | Direct buttons, single/dual-tap toggles, or 8-way POV hat |
| **Rotary Encoder** | 2 inputs (`74HC165` or GPIO) | Quarter-step bounce-immune taps (1, 2, or 4 counts/click) |
| **Rotary Switch / Resistor Ladder** | 1 pin per position, or 1 analog pin | Hold per position, tap per position, or Up/Down taps (up to 12 positions) |
| **Joystick / Pot / Analog Paddle** | 1 or 2 analog pins | Self-centering joystick or unipolar/bipolar axis |

In total per board: **60 buttons, an 8-way D-pad, and 8 axes**, from up to 8 `74HC165` shift registers (64 inputs) and 24 custom controls (10 on ATmega32U4).

---

## Multi-Device Rigs & Hardware Rig Link (Zero PC Software!)

Run multiple FlatShift controllers side by side cleanly: give each board a persistent **Board name** (`Wheel`, `Pedals`, `Shifter`) in Settings. When multiple FlatShift boards are plugged in, the configurator lets you pick which one to connect to rather than grabbing the wrong port.

```mermaid
flowchart LR
    P["FlatShift Pedals\n(Pro Micro · HX711 + Hall)"] -- "USB HID Axes" --> PC["PC / OpenFFBridge"]
    P -. "Hardware Rig Link (TX → RX)\n50 Hz Clutch% & Throttle%" .-> S["FlatShift Active FFB Shifter\n(ESP32-S3 · Dual 775 + AS5600)"]
    W["FlatShift Wheel\n(ESP32-C3/S3 · 74HC165)"] -- "BLE / USB HID" --> PC
    PC -. "Game Telemetry (AC / BeamNG / PCARS / ETS2)\nvia OpenFFBridge or USB" .-> S
    S -- "USB HID Gears" --> PC
```

- **Same-board pedals + shifter** share clutch/throttle internally automatically.
- **Separate Pedals + Shifter boards (Hardware Rig Link):** Enable **Hardware Rig Link (TX)** on your Pedals board and run one signal wire (`Pro Micro TX D1` through a simple `1 kΩ / 2 kΩ` 5V→3.3V divider) + `GND` into the Shifter ESP32-S3 (`GPIO 17 RX` + `GND`). Your active shifter gets real **Clutch Lockout, 40 Hz Gear Grind, and WOT Exit Lock** even with zero PC telemetry software running.
- **Full game telemetry (RPM, speed, redline, gear):** Pair with [OpenFFBridge](https://github.com/GameRiot6408/OpenFFBridge)'s built-in **Shifter Telemetry Bridge** (AC, ACC, AC Evo, BeamNG, Project CARS 1–3, AMS2, ETS2/ATS) — no SimHub needed.

---

## Why it feels fast and stays rock-solid

- **2,000 Hz zero-latency scanning.** All inputs are latched simultaneously (zero ghosting); presses are sent on first contact, with debounce applied *after* the edge so debounce never adds input lag.
- **Dormant-until-enabled architecture.** Features you haven't assigned consume 0 CPU and lock 0 GPIO pins.
- **Priority button outbox.** Moving an analog pedal or pot never holds up a paddle or button press.
- **7.5 ms Bluetooth LE with auto-recovery.** Requests the fastest BLE HID interval, rides out 3 seconds of interference, clears stalled pairings automatically, releases all buttons on a loose data wire, and runs a hardware watchdog.

---

## Supported Boards (1 Unified Binary Each)

| Board | Connects by | Key Capabilities | Default `74HC165` Pins (MISO, SCK, CS) |
|---|---|---|---|
| **ESP32-S3** | USB-OTG + BLE fallback | Wheels, Pedals (`HX711`/Hall), Shifters, **Dormant Dual-775 Active FFB** | `13, 12, 10` *(all 25 GPIOs free until FFB is enabled)* |
| **ESP32-C3** (Super Mini) | Bluetooth LE | Wireless steering wheels, button boxes, pedals, passive shifters | `5, 4, 7` |
| **ESP32-C6** | Bluetooth LE | Wireless wheels, button boxes, pedals, passive shifters | `20, 21, 18` |
| **ESP32** | Bluetooth LE | Wireless wheels, button boxes, pedals, passive shifters | `19, 18, 5` |
| **ESP32-S2** | USB-OTG | Wired wheels, pedals, passive shifters | `13, 12, 10` |
| **Raspberry Pi Pico / Pico 2** | USB | Wired wheels, pedals (`HX711`/Hall), passive shifters | `GP16, GP18, GP17` |
| **Pro Micro / Leonardo (`ATmega32U4`)** | USB | Wired wheels, **HX711 Load-Cell + Hall Pedals**, passive shifters, Rig Link TX | `14, 15, 10` |

> Except on the Pro Micro, you never need to configure shift-register pins manually — hold any button for one second and FlatShift finds them. If a board has no shift registers (standalone pedals or shifter), set **74HC165 chips → None**.

---

## Install

- **ESP32 boards (recommended):** Open the **[setup page](https://gameriot6408.github.io/FlatShift/)** (or install it offline inside **OpenFFBridge › Addons**), choose **Stable** or **Beta**, and press **Install firmware**. It detects the exact chip automatically and preserves your saved config across updates.
- **Raspberry Pi Pico / Pico 2:** Hold `BOOTSEL` while plugging in, then drag `flatshift-rp2040.uf2` or `flatshift-rp2350.uf2` from the setup page or [Releases](https://github.com/GameRiot6408/FlatShift/releases) onto the drive.
- **Pro Micro / Leonardo (`ATmega32U4`):** Flash `flatshift-atmega32u4-16mhz.hex` (5 V) or `flatshift-atmega32u4-8mhz.hex` (3.3 V) via `avrdude`, or open `firmware/FlatShift/FlatShift.ino` in Arduino IDE.

<details>
<summary><b>Arduino IDE build settings & Active FFB ESP32-S3 wiring pinout</b></summary>

### Arduino IDE Settings
Bluetooth boards require **NimBLE-Arduino** `2.6+`.

| Board | Tools Settings |
|---|---|
| ESP32-C3, C6, S2 | USB CDC On Boot: **Enabled** |
| ESP32-S3 | USB Mode: **USB-OTG (TinyUSB)**, USB CDC On Boot: **Enabled** |
| Pico / Pico 2 | [Earle Philhower's core](https://github.com/earlephilhower/arduino-pico), USB Stack: **Adafruit TinyUSB** |
| Pro Micro | Arduino Leonardo / SparkFun Pro Micro (match 16 MHz 5V or 8 MHz 3.3V) |

### ESP32-S3 Active FFB Shifter Pinout *(only claimed when `Active FFB Shifter` is enabled)*
| Function | ESP32-S3 GPIO | Connects To |
|---|---|---|
| Motor Y (Front/Back) | `GPIO 4` (`RPWM`), `GPIO 5` (`LPWM`), `GPIO 6` (`EN`) | BTS7960 #1 (20 kHz PWM) |
| Motor X (Left/Right) | `GPIO 7` (`RPWM`), `GPIO 15` (`LPWM`), `GPIO 16` (`EN`) | BTS7960 #2 (20 kHz PWM) |
| AS5600 #1 (Y I²C0) | `GPIO 8` (`SDA`), `GPIO 9` (`SCL`) | Y-Motor rear shaft magnet |
| AS5600 #2 (X I²C1) | `GPIO 10` (`SDA`), `GPIO 11` (`SCL`) | X-Motor rear shaft magnet |
| Layer 2 Push-Down | `GPIO 12` (pull-up to GND) | Gimbal push-down switch |
| Rig Link / Telemetry UART | `GPIO 17` (`RX`), `GPIO 18` (`TX`) | Pro Micro Pedals `TX` (via 5V→3.3V divider) or USB-UART |

</details>

<details>
<summary><b>Wiring shift registers, pedals, encoders & troubleshooting</b></summary>

### 74HC165 Shift Registers
- Power `74HC165` chips from **3V3** on 3.3 V boards (ESP32 / Pico) and **VCC** on 5 V Pro Micros.
- Fit a `100 nF` decoupling capacitor across VCC/GND on every chip.

### Controls
- **HX711 Load Cell:** Connect `DT` and `SCK` to any two free digital pins (`VCC` to 3.3 V on ESP32/Pico or 5 V on Pro Micro), choose **Load-cell Pedal (HX711)** in the configurator, then click **Set rest (0%)** and **Set max (100%)**.
- **Buttons, toggles, encoders, switches on pins:** Wire between the pin and `GND` (internal pull-up enabled automatically).
- **Pots & Hall sensors (`SS49E`):** Power from `3V3` (or `VCC` on 5 V Pro Micro) and `GND`; signal to any analog pin.

### Common Fixes
- **Windows calls a BLE wheel "8 axis 60 button device":** Run [flatshift-name.reg](https://gameriot6408.github.io/FlatShift/flatshift-name.reg) once and restart your game.
- **BLE dropouts or brownout restarts:** Add a `100 µF` capacitor across `5V` and `GND` and keep metal away from the ESP32 antenna.
- **Pairing stuck after a firmware upgrade:** Remove FlatShift in Windows Bluetooth settings, click **Forget paired PCs**, and pair again.

</details>

---

## Develop & Test

```sh
sh tests/run.sh                # C++ firmware unit tests under ASAN + UBSAN (g++)
node --test tests/*.test.mjs   # Control auto-learning, schema & manifest unit tests
sh tests/e2e.sh                # Real web configurator driving compiled firmware (Playwright)
```

- Serial & self-describing UI protocol: [docs/protocol.md](docs/protocol.md)
- Companion PC bridge & offline addon host: **[OpenFFBridge](https://github.com/GameRiot6408/OpenFFBridge)**

## License

[GNU GPL version 3 or later](LICENSE). Bundled: [esptool-js](https://github.com/espressif/esptool-js) (Apache 2.0) and the [Saira](https://github.com/Omnibus-Type/Saira) font (SIL OFL).
