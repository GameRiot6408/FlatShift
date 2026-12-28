// SPDX-License-Identifier: GPL-3.0-or-later
// Works out which pins the shift registers are soldered to.
//
// Only a 74HC165 output holds a pin firmly, which gives the data candidates.
// Then every clock and load combination is read again and again while someone
// taps a button. With the right pair exactly one bit of the chain changes. A
// wrong clock changes no bits or all of them, and a wrong load never changes.
#pragma once

#include "controls.h"

#if FS_CAN_FIND

namespace fs165 {

class Finder {
 public:
  ~Finder() { stop(); }

  bool active() const { return cells_ != nullptr; }
  uint8_t dataCandidates() const { return dataCount_; }

  // Pins that controls already use are left alone.
  void start(const Control* controls) {
    stop();
    controls_ = controls;
    pinCount_ = 0;
    for (uint8_t i = 0; i < sizeof(PINS); i++)
      if (pinFree(PINS[i])) pins_[pinCount_++] = PINS[i];
    outCount_ = dataCount_ = 0;
    steps_ = 0;
    rechecks_ = 0;
    for (uint8_t i = 0; i < pinCount_; i++) {
      const uint8_t p = pins_[i];
      halClaim(p);
      halInput(p, PULL_UP);
    }
    delayMicroseconds(50);
    held_ = 0;
    for (uint8_t i = 0; i < pinCount_; i++) {
      const uint8_t p = pins_[i];
      bool level = false;
      const bool held = halDriven(p, level);
      if (held) held_++;
      const bool unsure = held && level && boardPullUp(p);
      if (held && dataCount_ < MAX_DATA) data_[dataCount_++] = p;
      if (!held || unsure) out_[outCount_++] = p;
    }
    pairs_ = (uint16_t)(outCount_ * (outCount_ - 1));
    cells_ = (Cell*)calloc((size_t)pairs_ * dataCount_ + 1, sizeof(Cell));
    pass_ = 0;
    pair_ = 0;
    hits_ = 0;
    streak_ = 0;
  }

  void stop() {
    if (!cells_) return;
    free(cells_);
    cells_ = nullptr;
    for (uint8_t i = 0; i < pinCount_; i++) halInput(pins_[i], PULL_UP);
  }

  // Does a little work. Returns true once the pins are known.
  bool step(Pins& found, uint8_t& chips) {
    if (!cells_ || !pairs_) return false;
    // Chips that were not powered yet, or a wire just attached: start over.
    if (++steps_ >= RECHECK_STEPS) {
      steps_ = 0;
      // Also every 10 s, in case a button moved while learning the idle state.
      if (heldPins() != held_ || ++rechecks_ >= 10) start(controls_);
      return false;
    }
    if (!dataCount_) return false;
    for (uint8_t n = 0; n < PAIRS_PER_STEP; n++) {
      readPair(pair_);
      if (++pair_ < pairs_) continue;
      pair_ = 0;
      if (endOfPass(found, chips)) return true;
    }
    return false;
  }

 private:
  static const uint8_t MAX_DATA = 8;
  static const uint8_t PAIRS_PER_STEP = 2;
  static const uint8_t BASE_PASSES = 8;
  static const uint8_t CONFIRM = 3;
  static const uint16_t RECHECK_STEPS = 2000;  // about a second

  struct Cell {
    uint64_t base;
    uint64_t noisy;
  };

  bool pinFree(uint8_t p) const {
    for (uint8_t i = 0; i < MAX_CONTROLS; i++)
      if (usesPin(controls_[i], p)) return false;
    return true;
  }

  uint8_t heldPins() const {
    uint8_t n = 0;
    bool level;
    for (uint8_t i = 0; i < pinCount_; i++) n += halDriven(pins_[i], level);
    return n;
  }

  void pairPins(uint16_t pair, uint8_t& clk, uint8_t& load) const {
    const uint8_t a = (uint8_t)(pair / (outCount_ - 1));
    uint8_t b = (uint8_t)(pair % (outCount_ - 1));
    if (b >= a) b++;
    clk = out_[a];
    load = out_[b];
  }

  void readPair(uint16_t pair) {
    uint8_t clk, load;
    pairPins(pair, clk, load);
    halOutput(load, true);
    halOutput(clk, false);
    uint64_t v[MAX_DATA];
    // The first read empties whatever other combinations left in the chain.
    readAll(clk, load, v);
    readAll(clk, load, v);
    halInput(clk, PULL_UP);
    halInput(load, PULL_UP);

    for (uint8_t d = 0; d < dataCount_; d++) {
      if (data_[d] == clk || data_[d] == load) continue;
      Cell& c = cells_[(size_t)pair * dataCount_ + d];
      if (pass_ == 0) {
        c.base = v[d];
      } else if (pass_ < BASE_PASSES) {
        c.noisy |= v[d] ^ c.base;
      } else {
        const uint64_t diff = (v[d] ^ c.base) & ~c.noisy;
        if (!diff || (diff & (diff - 1))) continue;  // exactly one bit
        hits_++;
        hit_ = {pair, d, diff, v[d]};
      }
    }
  }

  void readAll(uint8_t clk, uint8_t load, uint64_t* v) {
    halWrite(load, false);
    halPause();
    halWrite(load, true);
    halPause();
    for (uint8_t d = 0; d < dataCount_; d++) v[d] = 0;
    for (uint8_t i = 0; i < MAX_CHIPS * 8; i++) {
      for (uint8_t d = 0; d < dataCount_; d++)
        if (halRead(data_[d])) v[d] |= 1ULL << i;
      halWrite(clk, true);
      halPause();
      halWrite(clk, false);
      halPause();
    }
  }

  bool endOfPass(Pins& found, uint8_t& chips) {
    if (pass_ < BASE_PASSES) {
      pass_++;
      return false;
    }
    // Believe it only if one combination, and always the same one, reacts.
    const bool same = hits_ == 1 && streak_ && hit_.pair == last_.pair && hit_.data == last_.data && hit_.bit == last_.bit;
    streak_ = hits_ == 1 ? (uint8_t)(same ? streak_ + 1 : 1) : 0;
    last_ = hit_;
    hits_ = 0;
    if (streak_ < CONFIRM) return false;

    found.data = data_[last_.data];
    pairPins(last_.pair, found.clk, found.load);
    chips = chipCount(last_.value, last_.bit, cells_[(size_t)last_.pair * dataCount_ + last_.data].noisy);
    stop();
    return true;
  }

  // Past the last chip the chain repeats one level. When that is the "pressed"
  // level, those chips do not exist. Otherwise it cannot be told, so assume 3.
  static uint8_t chipCount(uint64_t value, uint64_t bit, uint64_t noisy) {
    uint8_t used = 0;
    while (!(bit >> (used * 8) & 0xFF)) used++;
    const uint8_t others = (uint8_t)((value & ~bit) >> (used * 8));
    const uint8_t pressed = countBits(others) >= 4 ? 0x00 : 0xFF;
    uint8_t chips = MAX_CHIPS;
    while (chips > used + 1) {
      const uint8_t shift = (uint8_t)((chips - 1) * 8);
      const uint8_t byte = (uint8_t)(value >> shift);
      if (byte != pressed && !(uint8_t)(noisy >> shift)) break;
      chips--;
    }
    if (chips == MAX_CHIPS) chips = used < 3 ? 3 : (uint8_t)(used + 1);
    return chips;
  }

  struct Hit {
    uint16_t pair;
    uint8_t data;
    uint64_t bit;
    uint64_t value;
  };

  const Control* controls_ = nullptr;
  uint8_t pins_[sizeof(PINS)];
  uint8_t pinCount_ = 0;
  uint8_t out_[sizeof(PINS)];
  uint8_t data_[MAX_DATA];
  uint8_t outCount_ = 0;
  uint8_t dataCount_ = 0;
  uint8_t streak_ = 0;
  uint8_t held_ = 0;
  uint8_t rechecks_ = 0;
  uint16_t steps_ = 0;
  uint16_t pairs_ = 0;
  uint16_t pair_ = 0;
  uint16_t pass_ = 0;
  uint16_t hits_ = 0;
  Hit hit_ = {0, 0, 0, 0};
  Hit last_ = {0, 0, 0, 0};
  Cell* cells_ = nullptr;
};

}  // namespace fs165

#endif
