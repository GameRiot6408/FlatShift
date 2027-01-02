# Serial protocol (version 3)

One command per line at any baud rate over USB (115200 on a UART). Settings are saved at once.

| Command | Effect |
|---|---|
| `?` | Describe the board and its settings |
| `schema` | Stream compact PROGMEM UI schema (`sdef`, `cdefs`, `cdef`, `schema_end`) so the setup page renders firmware-defined settings and controls automatically |
| `stream <0..100>` | Status lines per second. Stops after 5 s without input |
| `ping` | Keeps the stream alive |
| `set pins <data> <clk> <load>` | MISO, SCK and CS |
| `set chips <0..8>` | Number of 74HC165 chips, 0 for none |
| `set debounce <1..50>` | Milliseconds of contact bounce to ignore |
| `set power <-12..9>` | Bluetooth power in dBm |
| `set tap <5..200>` | Milliseconds an encoder or switch tap lasts |
| `set name <label>` | Custom board name (up to 15 chars, e.g. `Shifter`, `Pedals`, `Wheel`) for multi-device rigs |
| `set rig_link <0\|1>` | Send live Pedal Clutch/Throttle telemetry on `Serial1 TX` for hardware-only FFB lockout |
| `set ffb_en <0\|1>` | *(ESP32-S3)* Enable/disable the dormant Active FFB Shifter engine (0 pins claimed when off) |
| `tare <slot>` | Zero a `CONTROL_PEDAL` (HX711 or Hall/pot) rest position to its live reading |
| `control <slot> <type> <out> <option> <deadzone> <lo> <mid> <hi> <src...>` | Add or replace a control |
| `control <slot> 0` | Remove one |
| `learn <0\|1>` | Watch the free pins, to recognise a control by moving it |
| `find` | Find the pins again |
| `forget` | Delete all Bluetooth pairings |
| `defaults` | Factory settings |
| `ffb zero\|test` | *(ESP32-S3 FFB builds)* Save current AS5600 angle as Neutral (`zero`) or fire a 110 ms racecar thonk test pulse (`test`) |
| `sim <rpm> <redline> <clutch> <throttle> <speed> <gear> [flags]` | *(ESP32-S3 FFB builds)* Feed live SimHub telemetry over USB CDC or `Serial1` (`GPIO 17/18`) for clutch lockout, 40 Hz gear grind, synchro drag, load exit lock, missed-shift kickout, and RPM vibration |

Replies are JSON lines with `t` set to `hello`, `cfg`, `control`, `sdef`, `cdefs`, `cdef`, `schema_end`, `ok` or `err`.

## Controls

| Type | Sources | Option / Parameters |
|---|---|---|
| 1 button | 1 | |
| 2 toggle | 1 | 0 every flip taps `out`; 1 on taps `out`, off taps `out`+1 |
| 3 encoder | 2 | Steps per click: 1, 2 or 4 |
| 4 rotary switch | 2 to 12, in order | 0 hold a button per position, 1 tap up or down, 2 tap a button per position |
| 5 rotary switch with resistors | An analog pin, then 2 to 11 levels (reading / 16, up to 254) | As above |
| 6 axis | An analog pin | 0 pot, 1 self-centring |
| 7 D-pad | 4: up, right, down, left | |
| 8 H / Sequential shifter (2-axis analog) | 12 entries: `pinY`, `pinX`, `pushWire` (or 254), `modeWire` (or 254), 6 X column centers `/ 16` (unused 254), `pushRest / 16` (254 = digital), `modeRest / 16` (254 = digital) | `option`: bits 0..2 = columns (`2..6`), bits 3..4 = push-down mode (`0` off, `1` G29 reverse-only, `2` all-gears double live, `3` all-gears double hands-free latch), bit 5 = swap seq dir, bit 6 = seq timed tap, bit 7 = force seq (software). `deadzone`: Y engage % (`20..90`). `lo`/`mid`/`hi`: Y rear, neutral, front raw readings (`0..4095`). |
| 9 H / Sequential shifter (switches / Hall per gear) | `pushWire` (or 254), `modeWire` (or 254), then 2 to 10 gear inputs | `option`: bits 0..2 = seq-down gear index (`0..7`), bits 3..7 same as type 8. `deadzone`: anti-misshift settle ms (`0..50`). `lo`: seq-up gear index. `mid`/`hi`: push-down and mode analog rest (`0..4095`, or `4096` for digital switch/A3144/74HC165). |
| 10 Pedal / Handbrake (HX711 load cell, Hall or pot) | 1 analog pin (`bit 0 = 0`) OR 2 digital pins `DT, SCK` (`bit 0 = 1`, HX711) | `out`: axis `0..7`. `option`: bit 0 = HX711, bits 1..3 = curve (`0..5`), bit 4 = auto-zero drift, bits 5..6 = adaptive smoothing (`0..3`). `mid`: role (`0` generic/handbrake, `1` throttle, `2` brake, `3` clutch). `lo`/`hi`: rest & max (`0..4095` ADC or `0..32767` packed HX711). |

A source is 0 to 63 for a shift register input, 128 + pin, or 254 for an unused optional modifier. `out` counts from 0: button 1 is 0, axis X is 0. `lo`, `mid` and `hi` are readings from 0 to 4095 (or 4096 for digital shifter modifiers).

## Status lines

```
s <status> <buttons> <inputs> <moved> <interval> <sent> <drops> <reason> <loop_us> <uptime_s> <data_pins>
a <8 axes> <raw readings of analog controls, in slot order (2 readings Y, X for type 8)>
l <pins low> <pins moved> <reading of each analog pin>
```

All hexadecimal. `l` replaces `a` while learning.

- `buttons`: 60 buttons, bit 0 first, then the D-pad in the top four bits (0 up, clockwise, 8 centre)
- `inputs`, `moved`: the shift register inputs now, and those that changed since the last line
- `interval`: in units of 1.25 ms. `reason`: the last NimBLE disconnect code
- `data_pins`: how many pins look like a shift register output while finding
- `status` bits: 1 chips not answering, 2 finding pins, 4 Bluetooth connected, 8 Bluetooth ready, 16 USB in use
- `pins low`, `pins moved`: bits in the order of `pins` in `hello`. Analog readings follow `adc`; ffff is a pin in use
