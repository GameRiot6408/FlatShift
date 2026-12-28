// SPDX-License-Identifier: GPL-3.0-or-later
// Reads a chain of 74HC165 shift registers. Every input is latched at the same
// instant, so any number of buttons can be held together.
#pragma once

#include "hal.h"

namespace fs165 {

static const uint8_t MAX_CHIPS = 8;

static inline uint8_t countBits(uint8_t v) {
  uint8_t n = 0;
  for (; v; v &= (uint8_t)(v - 1)) n++;
  return n;
}

// Byte 0 bit 0 is the first bit out: input H (D7) of the chip nearest the board.
static inline void chainRead(const Pins& p, uint8_t chips, uint8_t* out) {
  halWrite(p.load, false);
  halPause();
  halWrite(p.load, true);
  halPause();
  for (uint8_t c = 0; c < chips; c++) {
    uint8_t v = 0;
    for (uint8_t mask = 1; mask; mask = (uint8_t)(mask << 1)) {
      if (halRead(p.data)) v |= mask;
      halWrite(p.clk, true);
      halPause();
      halWrite(p.clk, false);
      halPause();
    }
    out[c] = v;
  }
}

class Chain {
 public:
  void begin(const Pins& pins, uint8_t chips) {
    pins_ = pins;
    chips_ = chips;
    memset(last_, 0, sizeof(last_));
    if (!chips) return;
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
    uint8_t v[MAX_CHIPS];
    chainRead(pins_, chips_, v);
    chainRead(pins_, chips_, v);
    uint8_t ones = 0;
    for (uint8_t c = 0; c < chips_; c++) ones = (uint8_t)(ones + countBits(v[c]));
    idle_ = ones > chips_ * 4 ? 0xFF : 0x00;
    memset(last_, 0, sizeof(last_));
  }

  // Active inputs as 1 bits. The chain is read twice and an input only changes
  // when both reads agree, which discards electrical spikes without waiting for
  // the next scan.
  const uint8_t* scan() {
    uint8_t a[MAX_CHIPS], b[MAX_CHIPS];
    chainRead(pins_, chips_, a);
    chainRead(pins_, chips_, b);
    for (uint8_t c = 0; c < chips_; c++) {
      const uint8_t differ = a[c] ^ b[c];
      last_[c] = (uint8_t)((last_[c] & differ) | ((a[c] ^ idle_) & ~differ));
    }
    return last_;
  }

  // False when the data wire is loose or the chips have no power.
  bool alive() {
#if FS_CAN_FIND
    bool level;
    return !chips_ || halDriven(pins_.data, level);
#else
    return true;
#endif
  }

 private:
  Pins pins_ = {0, 0, 0};
  uint8_t chips_ = 0;
  uint8_t idle_ = 0;
  uint8_t last_[MAX_CHIPS];
};

}  // namespace fs165
