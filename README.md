# FlatShift

Firmware that turns a steering wheel button board into a fast, dependable game controller, over **Bluetooth** or **USB**. It reads up to 32 buttons through 74HC165 shift registers, and it works out the wiring by itself.

**[Open the setup page](https://gameriot6408.github.io/FlatShift/)** in Chrome or Edge to install it and test your buttons.

![The setup page with several buttons lit at once](docs/img/page.png)

> **Early release (0.9.0).** Tested on a computer against simulated shift registers, and compiled for every board below. It has not been confirmed on real boards yet. Please [say how it goes](https://github.com/GameRiot6408/FlatShift/issues/new).

## Why it feels quick

- **Hold as many buttons as you like.** All inputs are captured at the same instant and sent together in one report. No ghosting, no missed combinations.
- **A press is sent on first contact.** The board scans 2,000 times a second. Contact bounce is ignored *after* the press, so it never adds delay, and one button never holds up another.
- **Quick taps are not lost.** Presses wait in order if the radio is busy.
- **Bluetooth at full speed.** It asks the PC for a 7.5 ms interval, the fastest Bluetooth LE normally allows, and asks again if the PC picks something slower.

## Why it stays connected

- Rides out up to 3 seconds of interference before the connection drops.
- If it does drop, it is discoverable again at once and reconnects by itself.
- A half-finished pairing is cleared after 30 seconds instead of blocking the wheel.
- A loose data wire releases every button instead of pressing random ones.
- A watchdog restarts the board if the firmware ever hangs.
- The setup page shows how often it dropped, why, and whether the power dipped.

## Boards

| Board | Connects by | Default pins: MISO, SCK, CS |
|---|---|---|
| ESP32-C3 (such as the Super Mini) | Bluetooth | 5, 4, 7 |
| ESP32-C6 | Bluetooth | 20, 21, 18 |
| ESP32 | Bluetooth | 19, 18, 5 |
| ESP32-S3 | USB when plugged into a PC, otherwise Bluetooth | 13, 12, 10 |
| ESP32-S2 | USB | 13, 12, 10 |
| Raspberry Pi Pico, Pico 2 | USB | GP16, GP18, GP17 |
| Pro Micro, Leonardo (ATmega32U4) | USB | 14, 15, 10 |

The USB port on the C3 and C6 can only be a serial port. That is fixed in the chip, so no firmware can make them wired controllers. For a wired wheel, the ESP32-S3 is the closest replacement.

Except on the Pro Micro, you never need to know the pins. After installing, hold any button for a second and FlatShift finds them.

## Install

**ESP32 boards:** open the [setup page](https://gameriot6408.github.io/FlatShift/), press **Install firmware** and pick the port. It detects the exact chip.

**Pico:** hold BOOTSEL while plugging in, then drag the `.uf2` from the setup page or [Releases](https://github.com/GameRiot6408/FlatShift/releases) onto the drive.

**Arduino IDE, any board:** open `firmware/FlatShift/FlatShift.ino`. Bluetooth boards need the **NimBLE-Arduino** library, version 2.6 or newer.

| Board | Settings under Tools |
|---|---|
| ESP32-C3, C6 | USB CDC On Boot: Enabled |
| ESP32-S3 | USB Mode: USB-OTG (TinyUSB), USB CDC On Boot: Enabled |
| ESP32-S2 | USB CDC On Boot: Enabled |
| Pico | [Earle Philhower's core](https://github.com/earlephilhower/arduino-pico), USB Stack: Adafruit TinyUSB |
| Pro Micro | Arduino Leonardo, or SparkFun Pro Micro with the right voltage |

## Pair over Bluetooth

1. If the wheel was paired with other firmware before, **remove it from your PC first**. Windows remembers the old layout and will not connect properly otherwise.
2. On Windows: Settings, Bluetooth & devices, Add device, Bluetooth, **FlatShift**.
3. Bind the buttons in your game.

## Wire it

| 74HC165 board | Microcontroller |
|---|---|
| VCC | **3V3**, not 5V (except on a 5 V Pro Micro: VCC) |
| GND | GND |
| MISO (first chip's QH) | any usable pin |
| SCK (CLK) | any usable pin |
| CS (SH/LD) | any usable pin |

- Every input needs a resistor to VCC or GND. Either works, and it is detected at power-on.
- Fit a 100 nF capacitor across VCC and GND of every 74HC165. Missing ones are a common cause of random presses.
- With VCC at 5 V, the chips send 5 V into pins that only tolerate 3.3 V, and may not register the 3.3 V clock reliably.

## Trouble?

| What happens | Try |
|---|---|
| It drops out now and then | Connect USB and look at **Dropouts** on the setup page. "Signal lost" points to antenna, distance or power. Keep metal and wires away from the board's antenna end, and use a short extension cable to bring the PC's Bluetooth dongle closer. |
| "Power dipped too low" | A stronger supply or battery, and a 100 µF capacitor across the board's 5V and GND. |
| "Pairing keys no longer match" | Remove FlatShift from the PC, press **Forget paired PCs**, pair again. |
| The page finds no shift registers | Power, ground, and the MISO wire. |
| One press counts twice | Raise the contact bounce time. |

## Develop

```sh
sh tests/run.sh   # firmware against simulated shift registers (g++)
sh tests/e2e.sh   # the setup page driving the firmware (needs Playwright)
```

The serial protocol is in [docs/protocol.md](docs/protocol.md). Related: [HeelToe](https://github.com/GameRiot6408/HeelToe), the same idea for load cell pedals.

## License

[GNU GPL version 3 or later](LICENSE). Bundled: [esptool-js](https://github.com/espressif/esptool-js) (Apache 2.0) and the [Saira](https://github.com/Omnibus-Type/Saira) font (SIL OFL).
