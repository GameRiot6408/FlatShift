# FlatShift

Firmware that turns a DIY steering wheel or button box into a fast, dependable game controller, over **Bluetooth** or **USB**. Buttons, encoders, 6 and 12 position switches, toggles, D-pads, pots, paddles and joysticks, on 74HC165 shift registers or straight on the board's pins. It works out the wiring by itself.

**[Open the setup page](https://gameriot6408.github.io/FlatShift/)** in Chrome or Edge to install it and test your buttons.

![The setup page with several buttons lit at once](docs/img/page.png)

> **Early release (0.10.0).** Tested on a computer against simulated wiring, and compiled for every board below. It has not been confirmed on real boards yet. Please [say how it goes](https://github.com/GameRiot6408/FlatShift/issues/new).

## What you can connect

| Control | Wires | What the game sees |
|---|---|---|
| Button | A shift register input, or a pin | A button |
| Rotary encoder | Two | One button tap per click, a different button each way |
| Rotary switch, up to 12 positions | One per position, or one analog pin with a resistor ladder | A button held per position, a tap per position, or taps up and down |
| Toggle switch | One | A tap on every flip, or separate buttons for on and off |
| D-pad, 5-way or funky switch | Four, plus its push button | The D-pad, in 8 directions |
| Joystick | Two analog pins | Two axes with a centre dead zone |
| Pot, slider, analog paddle, handbrake | One analog pin | An axis |
| H / Sequential shifter (2-axis analog) | Two analog pins (Hall `SS49E` or pots), plus optional push-down and mode sensors | 4 to 12+ H-pattern gear buttons, double push-down layer (G29 reverse or ETS2 16-gear latch), and separate sequential up/down buttons |
| H / Sequential shifter (switches / Hall per gear) | 2 to 10 switch, `A3144` Hall or shift-register inputs, plus optional push-down and mode sensors | Same customizable H-pattern, push-down double layer and sequential modes |

In total: **60 buttons, a D-pad and 8 axes**, from up to 8 shift registers (64 inputs) and 24 controls (10 on a Pro Micro).

To add one, press **Add a control** on the setup page, choose what it is and **move it**. FlatShift finds its wires, its range and its order. Shift register inputs you do not assign stay ordinary buttons.

## Why it feels quick

- **Hold as many buttons as you like.** All inputs are captured at the same instant and sent together in one report. No ghosting, no missed combinations.
- **A press is sent on first contact.** The board scans 2,000 times a second. Contact bounce is ignored *after* the press, so it never adds delay, and one button never holds up another.
- **Quick taps are not lost.** Presses wait in order if the radio is busy.
- **Moving a pot never holds up a button.** Buttons always go first.
- **Bluetooth at full speed.** It asks the PC for a 7.5 ms interval, the fastest Bluetooth LE normally allows, and asks again if the PC picks something slower.

## Why it stays connected

- Rides out up to 3 seconds of interference before the connection drops.
- If it does drop, it is discoverable again at once and reconnects by itself.
- A half-finished pairing is cleared after 30 seconds instead of blocking the wheel.
- A loose data wire releases every button instead of pressing random ones.
- A watchdog restarts the board if the firmware ever hangs.
- The setup page shows how often it dropped, why, and whether the power dipped.

## Boards

| Board | Connects by | Analog pins | Default pins: MISO, SCK, CS |
|---|---|---|---|
| ESP32-C3 (such as the Super Mini) | Bluetooth | 0 to 4 | 5, 4, 7 |
| ESP32-C6 | Bluetooth | 0 to 6 | 20, 21, 18 |
| ESP32 | Bluetooth | 32 to 36, 39 | 19, 18, 5 |
| ESP32-S3 | USB when plugged into a PC, otherwise Bluetooth | 1, 2, 4 to 10 | 13, 12, 10 |
| ESP32-S2 | USB | 1 to 10 | 13, 12, 10 |
| Raspberry Pi Pico, Pico 2 | USB | GP26 to 28 | GP16, GP18, GP17 |
| Pro Micro, Leonardo (ATmega32U4) | USB | A0 to A3 (18 to 21), 4, 6, 8, 9, 10 | 14, 15, 10 |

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

1. If the wheel was paired before with other firmware, **or with FlatShift 0.9**, **remove it from your PC first**. Windows remembers the old layout and will not connect properly otherwise.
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

### Controls

| Control | How |
|---|---|
| Button, toggle, encoder, rotary switch, D-pad on **pins** | Between the pin and GND. The board supplies the pull-up. An encoder's or switch's common wire goes to GND. |
| The same on **shift register inputs** | Like the buttons already there: if your buttons connect the input to GND, so does the common wire. |
| Pot or joystick | Outer wires to **3V3** and GND, middle wire to an analog pin. On a Pro Micro use VCC. 10 kΩ is a good size. |
| Rotary switch with resistors | Equal resistors in a row from 3V3 to GND, one position on each joint, the common wire to an analog pin. 1 kΩ each works well. |

- **ESP32-C3 and other ESP32 boards cannot measure all the way to 3.3 V.** The top of a pot's travel can read flat. If yours does, put a resistor between 3V3 and the pot: about 3.3 kΩ for a 10 kΩ pot.
- **On the ESP32-C3, leave GPIO 2, 8 and 9 for last.** They choose how the chip starts, so a switch that holds one of them to GND at power-on can stop it from booting.
- Encoders work on shift registers too. Every input is read 2,000 times a second.

## Trouble?

| What happens | Try |
|---|---|
| It drops out now and then | Connect USB and look at **Dropouts** on the setup page. "Signal lost" points to antenna, distance or power. Keep metal and wires away from the board's antenna end, and use a short extension cable to bring the PC's Bluetooth dongle closer. |
| "Power dipped too low" | A stronger supply or battery, and a 100 µF capacitor across the board's 5V and GND. |
| "Pairing keys no longer match" | Remove FlatShift from the PC, press **Forget paired PCs**, pair again. |
| The page finds no shift registers | Power, ground, and the MISO wire. |
| Windows or a game calls it "8 axis 60 button device" | Windows cannot read the name of a Bluetooth LE controller. Open [flatshift-name.reg](https://gameriot6408.github.io/FlatShift/flatshift-name.reg) once to name it. Over USB the name shows by itself. |
| One press counts twice | Raise the contact bounce time. |
| An encoder needs two clicks, or counts two per click | Change **One click is** on the setup page. |
| The game misses fast encoder clicks | Raise how long taps last. |
| Buttons do odd things after updating | Remove FlatShift from the PC and pair again. The controller layout changed in 0.10. |

## Develop

```sh
sh tests/run.sh   # firmware against simulated wiring (g++)
node --test tests/*.test.mjs   # recognising controls by moving them
sh tests/e2e.sh   # the setup page driving the firmware (needs Playwright)
```

The serial protocol is in [docs/protocol.md](docs/protocol.md). Related: [HeelToe](https://github.com/GameRiot6408/HeelToe), the same idea for load cell pedals.

## License

[GNU GPL version 3 or later](LICENSE). Bundled: [esptool-js](https://github.com/espressif/esptool-js) (Apache 2.0) and the [Saira](https://github.com/Omnibus-Type/Saira) font (SIL OFL).
