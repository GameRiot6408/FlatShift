// SPDX-License-Identifier: GPL-3.0-or-later
// Serial output that can never stall the buttons: text is queued here and
// drained only as fast as the USB port says it can take it.
#pragma once

#include "platform.h"

namespace fs165 {

template <uint16_t SIZE>  // power of two
class TxBuffer : public Print {
 public:
  using Print::write;

  size_t write(uint8_t c) override {
    const uint16_t next = (uint16_t)((head_ + 1) & (SIZE - 1));
    if (next == tail_) return 0;
    data_[head_] = c;
    head_ = next;
    return 1;
  }

  uint16_t space() const { return (uint16_t)((tail_ - head_ - 1) & (SIZE - 1)); }
  void clear() { head_ = tail_ = 0; }

  template <typename Port>
  void pump(Port& port) {
    while (head_ != tail_) {
      const int room = port.availableForWrite();
      if (room <= 0) return;
      uint16_t chunk = head_ > tail_ ? (uint16_t)(head_ - tail_) : (uint16_t)(SIZE - tail_);
      if (chunk > (uint16_t)room) chunk = (uint16_t)room;
      const size_t sent = port.write(data_ + tail_, chunk);
      if (!sent) return;
      tail_ = (uint16_t)((tail_ + sent) & (SIZE - 1));
    }
  }

  // Hexadecimal needs no divisions, which are slow on 8-bit chips.
  void hexUnsigned(uint32_t v) {
    char digits[8];
    uint8_t n = 0;
    do {
      const uint8_t d = (uint8_t)(v & 15);
      digits[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
      v >>= 4;
    } while (v);
    while (n) write((uint8_t)digits[--n]);
  }

 private:
  uint8_t data_[SIZE];
  uint16_t head_ = 0;
  uint16_t tail_ = 0;
};

}  // namespace fs165
