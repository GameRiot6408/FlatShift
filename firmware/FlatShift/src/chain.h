// SPDX-License-Identifier: GPL-3.0-or-later
// Reads a chain of 74HC165 shift registers. Every input is latched at the same
// instant, so any number of buttons can be held together.
#pragma once

#include "hal.h"

namespace fs165 {

static const uint8_t MAX_CHIPS = 4;

// Bit 0 is the first bit out: input H (D7) of the chip nearest the board.
static inline uint32_t chainRead(const Pins& p, uint8_t bits) {
  halWrite(p.load, false);
  halPause();
  halWrite(p.load, true);
  halPause();
  uint32_t v = 0;
  for (uint8_t i = 0; i < bits; i++) {
    if (halRead(p.data)) v |= 1UL << i;
    halWrite(p.clk, true);
    halPause();
    halWrite(p.clk, false);
    halPause();
  }
  return v;
}

static inline uint32_t bitsMask(uint8_t bits) { return bits >= 32 ? 0xFFFFFFFFUL : (1UL << bits) - 1; }

static inline uint8_t countBits(uint32_t v) {
  uint8_t n = 0;
  for (; v; v &= v - 1) n++;
  return n;
}

class Chain {
 public:
  void begin(const Pins& pins, uint8_t chips) {
    pins_ = pins;
    bits_ = (uint8_t)(chips * 8);
    halClaim(pins.data);
    halClaim(pins.clk);
    halClaim(pins.load);
    halInput(pins.data, PULL_UP);
    halOutput(pins.clk, false);
    halOutput(pins.load, true);
    learnIdle();
  }

  // Pulled up or pulled down, most buttons are not pressed at power-on.
  void learnIdle() {
    chainRead(pins_, bits_);
    idle_ = countBits(chainRead(pins_, bits_)) * 2 > bits_ ? bitsMask(bits_) : 0;
    last_ = 0;
  }

  // Pressed buttons as 1 bits. The chain is read twice and an input only
  // changes when both reads agree, which discards electrical spikes without
  // waiting for the next scan.
  uint32_t scan() {
    const uint32_t a = chainRead(pins_, bits_);
    const uint32_t b = chainRead(pins_, bits_);
    const uint32_t agree = ~(a ^ b);
    last_ = ((last_ & ~agree) | ((a ^ idle_) & agree)) & bitsMask(bits_);
    return last_;
  }

  // False when the data wire is loose or the chips have no power.
  bool alive() {
#if FS_CAN_FIND
    bool level;
    return halDriven(pins_.data, level);
#else
    return true;
#endif
  }

 private:
  Pins pins_ = {0, 0, 0};
  uint8_t bits_ = 0;
  uint32_t idle_ = 0;
  uint32_t last_ = 0;
};

}  // namespace fs165
