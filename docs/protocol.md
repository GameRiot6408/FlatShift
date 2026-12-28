# Serial protocol (version 2)

One command per line at any baud rate over USB (115200 on a UART). Settings are saved at once.

| Command | Effect |
|---|---|
| `?` | Describe the board and its settings |
| `stream <0..100>` | Status lines per second. Stops after 5 s without input |
| `ping` | Keeps the stream alive |
| `set pins <data> <clk> <load>` | MISO, SCK and CS |
| `set chips <0..8>` | Number of 74HC165 chips, 0 for none |
| `set debounce <1..50>` | Milliseconds of contact bounce to ignore |
| `set power <-12..9>` | Bluetooth power in dBm |
| `set tap <5..200>` | Milliseconds an encoder or switch tap lasts |
| `control <slot> <type> <out> <option> <deadzone> <lo> <mid> <hi> <src...>` | Add or replace a control |
| `control <slot> 0` | Remove one |
| `learn <0\|1>` | Watch the free pins, to recognise a control by moving it |
| `find` | Find the pins again |
| `forget` | Delete all Bluetooth pairings |
| `defaults` | Factory settings |

Replies are JSON lines with `t` set to `hello`, `cfg`, `control`, `ok` or `err`.

## Controls

| Type | Sources | Option |
|---|---|---|
| 1 button | 1 | |
| 2 toggle | 1 | 0 every flip taps `out`; 1 on taps `out`, off taps `out`+1 |
| 3 encoder | 2 | Steps per click: 1, 2 or 4 |
| 4 rotary switch | 2 to 12, in order | 0 hold a button per position, 1 tap up or down, 2 tap a button per position |
| 5 rotary switch with resistors | An analog pin, then 2 to 11 levels (reading / 16, up to 254) | As above |
| 6 axis | An analog pin | 0 pot, 1 self-centring |
| 7 D-pad | 4: up, right, down, left | |

A source is 0 to 63 for a shift register input, or 128 + pin. `out` counts from 0: button 1 is 0, axis X is 0. `lo`, `mid` and `hi` are readings from 0 to 4095, for axes only.

## Status lines

```
s <status> <buttons> <inputs> <moved> <interval> <sent> <drops> <reason> <loop_us> <uptime_s> <data_pins>
a <8 axes> <reading of each analog control, in slot order>
l <pins low> <pins moved> <reading of each analog pin>
```

All hexadecimal. `l` replaces `a` while learning.

- `buttons`: 60 buttons, bit 0 first, then the D-pad in the top four bits (0 up, clockwise, 8 centre)
- `inputs`, `moved`: the shift register inputs now, and those that changed since the last line
- `interval`: in units of 1.25 ms. `reason`: the last NimBLE disconnect code
- `data_pins`: how many pins look like a shift register output while finding
- `status` bits: 1 chips not answering, 2 finding pins, 4 Bluetooth connected, 8 Bluetooth ready, 16 USB in use
- `pins low`, `pins moved`: bits in the order of `pins` in `hello`. Analog readings follow `adc`; ffff is a pin in use
