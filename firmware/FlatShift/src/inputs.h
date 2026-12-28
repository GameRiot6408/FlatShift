// SPDX-License-Identifier: GPL-3.0-or-later
// On/off inputs from the shift registers and from single pins, debounced.
#pragma once

#include <stdint.h>
#include <string.h>

namespace fs165 {

static const uint8_t LOCAL_BASE = 64;  // 0..63 shift registers, then single pins
static const uint8_t MAX_LOCAL = 32;

struct Bits {
  uint8_t b[(LOCAL_BASE + MAX_LOCAL) / 8];
  bool get(uint8_t i) const { return b[i >> 3] >> (i & 7) & 1; }
  void put(uint8_t i, bool v) {
    const uint8_t mask = (uint8_t)(1 << (i & 7));
    if (v)
      b[i >> 3] |= mask;
    else
      b[i >> 3] &= (uint8_t)~mask;
  }
  void clear() { memset(b, 0, sizeof(b)); }
};

// Reports a press or release the moment it happens, then ignores that one input
// briefly while its contacts settle. No delay, no effect on the others.
class Debouncer {
 public:
  Debouncer() { reset(); }
  const Bits& state() const { return state_; }

  void reset() {
    state_.clear();
    locked_.clear();
  }

  void update(const Bits& raw, uint32_t nowMs, uint8_t lockMs) {
    const uint8_t now = (uint8_t)nowMs;
    for (uint8_t k = 0; k < sizeof(raw.b); k++) {
      for (uint8_t i = 0, l = locked_.b[k]; l; i++, l >>= 1)
        if ((l & 1) && (uint8_t)(now - since_[k * 8 + i]) > lockMs) locked_.b[k] &= (uint8_t)~(1 << i);
      const uint8_t change = (uint8_t)((raw.b[k] ^ state_.b[k]) & ~locked_.b[k]);
      if (!change) continue;
      state_.b[k] ^= change;
      locked_.b[k] |= change;
      for (uint8_t i = 0, c = change; c; i++, c >>= 1)
        if (c & 1) since_[k * 8 + i] = now;
    }
  }

 private:
  Bits state_;
  Bits locked_;
  uint8_t since_[LOCAL_BASE + MAX_LOCAL];
};

}  // namespace fs165
