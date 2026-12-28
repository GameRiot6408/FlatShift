// SPDX-License-Identifier: GPL-3.0-or-later
// Reports a press or release the moment it happens, then ignores that one
// button briefly while its contacts settle. No delay, no effect on the others.
#pragma once

#include <stdint.h>

namespace fs165 {

class Debouncer {
 public:
  uint32_t state() const { return state_; }

  void reset() {
    state_ = 0;
    locked_ = 0;
  }

  // Returns true when the state changed.
  bool update(uint32_t raw, uint32_t nowUs, uint32_t lockUs) {
    for (uint32_t l = locked_; l; l &= l - 1) {
      const uint8_t i = lowest(l);
      if (nowUs - since_[i] >= lockUs) locked_ &= ~(1UL << i);
    }
    const uint32_t change = (raw ^ state_) & ~locked_;
    if (!change) return false;
    state_ ^= change;
    locked_ |= change;
    for (uint32_t c = change; c; c &= c - 1) since_[lowest(c)] = nowUs;
    return true;
  }

 private:
  static uint8_t lowest(uint32_t v) { return (uint8_t)__builtin_ctzl(v); }

  uint32_t state_ = 0;
  uint32_t locked_ = 0;
  uint32_t since_[32];
};

// Button states waiting to be sent, oldest first, so a quick tap is never lost
// between two radio slots. If the link stalls, the oldest are dropped; every
// entry is a full state, so the PC always ends up right.
class Outbox {
 public:
  void clear() { count_ = 0; }
  bool empty() const { return !count_; }
  uint32_t front() const { return items_[head_]; }
  void pop() {
    head_ = (uint8_t)((head_ + 1) % SIZE);
    count_--;
  }
  void push(uint32_t v) {
    if (count_ == SIZE) pop();
    items_[(head_ + count_) % SIZE] = v;
    count_++;
  }

 private:
  static const uint8_t SIZE = 12;
  uint32_t items_[SIZE];
  uint8_t head_ = 0;
  uint8_t count_ = 0;
};

}  // namespace fs165
