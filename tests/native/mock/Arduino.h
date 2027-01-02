// SPDX-License-Identifier: GPL-3.0-or-later
// A tiny stand-in for the Arduino core so the real firmware can run on a PC,
// with simulated 74HC165 chips and a virtual clock.
#pragma once

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>

#define PROGMEM
#define PSTR(s) (s)
#define strcmp_P strcmp
class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper*>(s))

#define LOW 0
#define HIGH 1
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2

namespace sim {

inline uint64_t nowUs = 0;

// Up to eight 74HC165 chips on one data, clock and load line, seen through the
// microcontroller's pins, including pulls and unconnected pins.
struct Board {
  int data = 5, clk = 4, load = 7;
  int chips = 3;
  bool activeLow = true;  // pull-up resistors, buttons to ground
  bool ser = false;       // level fed into the end of the chain
  bool powered = true;
  bool dataWire = true;
  uint64_t pressed = 0;  // bit 0 = first bit out
  std::function<uint64_t()> noise = [] { return 0ull; };  // inputs flipped at a latch
  uint32_t latches = 0;

  uint64_t reg = 0;
  bool clkNow = false, loadNow = true;

  uint64_t used() const { return chips >= 8 ? ~0ull : (1ull << (chips * 8)) - 1; }
  uint64_t inputs() const {
    return (activeLow ? ~pressed : pressed) & used();
  }
  bool out() const { return reg & 1; }
};

struct Pin {
  bool isOut = false, lvl = false;
  int pull = 0;  // 0 off, 1 up, 2 down
};

inline Board board;
inline Pin pins[64];
inline bool grounded[64];  // a closed switch to ground
inline int pot[64];        // a voltage on the pin 0..4095, or -1
inline int32_t hx711[64];  // simulated 24-bit HX711 value keyed by DT pin
inline bool hx711Ready[64];
inline std::function<int()> hiss = [] { return 0; };  // analog noise
inline uint32_t fights = 0;  // two outputs driving one wire to different levels

inline bool net(int p) {
  if (pins[p].isOut) return pins[p].lvl;
  return pins[p].pull == 1;
}
inline void settle() {
  Board& b = board;
  if (!b.powered) return;
  const bool load = net(b.load), clk = net(b.clk);
  if (b.loadNow && !load) {
    b.latches++;
    b.reg = b.inputs() ^ b.noise();
    // Past the last chip comes whatever is wired to the serial input.
    if (b.ser) b.reg |= ~b.used();
  }
  if (load && clk && !b.clkNow) b.reg = (b.reg >> 1) | (b.ser ? 1ull << 63 : 0);
  b.loadNow = load;
  b.clkNow = clk;
  if (b.dataWire && pins[b.data].isOut && pins[b.data].lvl != b.out()) fights++;
}
inline int analog(int p) {
  nowUs += 60;
  if (grounded[p]) return 0;
  if (pot[p] < 0) return pins[p].pull == 1 ? 4095 : 1300;  // floating
  const int v = pot[p] + hiss();
  return v < 0 ? 0 : v > 4095 ? 4095 : v;
}
inline void input(int p, int pull) { pins[p].isOut = false; pins[p].pull = pull; settle(); }
inline void output(int p, bool v) { pins[p].lvl = v; pins[p].isOut = true; settle(); }
inline void write(int p, bool v) { pins[p].lvl = v; settle(); }
inline bool level(int p) {
  if (p == board.data && board.powered && board.dataWire) return board.out();
  if (grounded[p]) return false;
  if (pot[p] >= 0) return pot[p] > 2048;
  if (p == 8 || p == 9) return !pins[p].isOut || pins[p].lvl;  // pull-ups fitted on the board
  return net(p);
}

}  // namespace sim

inline unsigned long micros() { return (unsigned long)(uint32_t)sim::nowUs; }
inline unsigned long millis() { return (unsigned long)(uint32_t)(sim::nowUs / 1000); }
inline void delayMicroseconds(unsigned int us) { sim::nowUs += us; }
inline void delay(unsigned long ms) { sim::nowUs += ms * 1000ULL; }
inline void noInterrupts() {}
inline void interrupts() {}
class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t c) = 0;
  virtual size_t write(const uint8_t* p, size_t n) {
    size_t i = 0;
    while (i < n && write(p[i])) i++;
    return i;
  }
  size_t print(const char* s) { return write(reinterpret_cast<const uint8_t*>(s), strlen(s)); }
  size_t print(const __FlashStringHelper* s) { return print(reinterpret_cast<const char*>(s)); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t print(unsigned char v) { return print((unsigned long)v); }
  size_t print(int v) { return print((long)v); }
  size_t print(unsigned int v) { return print((unsigned long)v); }
  size_t print(long v) { return print(std::to_string(v).c_str()); }
  size_t print(unsigned long v) { return print(std::to_string(v).c_str()); }
};

class MockSerial : public Print {
 public:
  using Print::write;
  std::string rx;
  std::string tx;
  int room = 64;  // what availableForWrite() reports; 0 = the PC is not reading
  void begin(long) {}
  int available() { return (int)rx.size(); }
  int read() {
    if (rx.empty()) return -1;
    const int c = (uint8_t)rx[0];
    rx.erase(0, 1);
    return c;
  }
  int availableForWrite() { return room; }
  size_t write(uint8_t c) override {
    tx.push_back((char)c);
    return 1;
  }
};

inline MockSerial Serial;
inline MockSerial Serial1;
