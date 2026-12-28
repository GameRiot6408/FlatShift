# Serial protocol (version 1)

One command per line at any baud rate over USB (115200 on a UART). Settings are saved at once.

| Command | Effect |
|---|---|
| `?` | Describe the board and its settings |
| `stream <0..100>` | Status lines per second. Stops after 5 s without input |
| `ping` | Keeps the stream alive |
| `set pins <data> <clk> <load>` | MISO, SCK and CS |
| `set chips <1..4>` | Number of 74HC165 chips |
| `set debounce <1..50>` | Milliseconds of contact bounce to ignore |
| `set power <-12..9>` | Bluetooth power in dBm |
| `find` | Find the pins again |
| `forget` | Delete all Bluetooth pairings |
| `defaults` | Factory settings |

Replies are JSON lines with `t` set to `hello`, `cfg`, `ok` or `err`.

## Status line

```
s <status> <buttons> <raw> <interval> <sent> <drops> <reason> <loop_us> <uptime_s> <data_pins>
```

All hexadecimal. `buttons` has bit 0 for button 1. `interval` is in units of 1.25 ms. `reason` is the last NimBLE disconnect code. `data_pins` is how many pins look like a shift register output while finding.

`status` bits: 1 chips not answering, 2 finding pins, 4 Bluetooth connected, 8 Bluetooth ready, 16 USB in use.
