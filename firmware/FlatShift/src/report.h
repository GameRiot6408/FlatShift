// SPDX-License-Identifier: GPL-3.0-or-later
// The controller the PC sees: 60 buttons, a D-pad and 8 axes in 20 bytes, the
// most that always fits one Bluetooth packet.
#pragma once

#include <string.h>

#include "platform.h"

namespace fs165 {

static const uint8_t HID_REPORT_ID = 3;
static const uint8_t BUTTONS = 60;
static const uint8_t AXES = 8;
static const uint16_t AXIS_MAX = 4095;
static const uint16_t AXIS_MID = 2048;
static const uint8_t HAT_CENTER = 8;  // 0 is up, then clockwise

static const uint8_t HID_DESCRIPTOR[] PROGMEM = {
    0x05, 0x01,           // Usage Page (Generic Desktop)
    0x09, 0x05,           // Usage (Gamepad)
    0xA1, 0x01,           // Collection (Application)
    0x85, HID_REPORT_ID,  //   Report ID
    0x05, 0x09,           //   Usage Page (Button)
    0x19, 0x01,           //   Usage Minimum (1)
    0x29, BUTTONS,        //   Usage Maximum (60)
    0x15, 0x00,           //   Logical Minimum (0)
    0x25, 0x01,           //   Logical Maximum (1)
    0x75, 0x01,           //   Report Size (1)
    0x95, BUTTONS,        //   Report Count (60)
    0x81, 0x02,           //   Input (Data, Variable, Absolute)
    0x05, 0x01,           //   Usage Page (Generic Desktop)
    0x09, 0x39,           //   Usage (Hat Switch)
    0x15, 0x00,           //   Logical Minimum (0)
    0x25, 0x07,           //   Logical Maximum (7)
    0x35, 0x00,           //   Physical Minimum (0)
    0x46, 0x3B, 0x01,     //   Physical Maximum (315)
    0x65, 0x14,           //   Unit (Degrees)
    0x75, 0x04,           //   Report Size (4)
    0x95, 0x01,           //   Report Count (1)
    0x81, 0x42,           //   Input (Data, Variable, Absolute, Null State)
    0x65, 0x00,           //   Unit (None)
    0x45, 0x00,           //   Physical Maximum (same as logical)
    0x09, 0x30,           //   Usage (X)
    0x09, 0x31,           //   Usage (Y)
    0x09, 0x32,           //   Usage (Z)
    0x09, 0x33,           //   Usage (Rx)
    0x09, 0x34,           //   Usage (Ry)
    0x09, 0x35,           //   Usage (Rz)
    0x09, 0x36,           //   Usage (Slider)
    0x09, 0x37,           //   Usage (Dial)
    0x26, 0xFF, 0x0F,     //   Logical Maximum (4095)
    0x75, 0x0C,           //   Report Size (12)
    0x95, AXES,           //   Report Count (8)
    0x81, 0x02,           //   Input (Data, Variable, Absolute)
    0xC0                  // End Collection
};

// Buttons 1..60 as bits 0..59, the D-pad in the last four.
struct Buttons {
  uint8_t b[8];
  void clear() {
    memset(b, 0, sizeof(b));
    b[7] = HAT_CENTER << 4;
  }
  void press(uint8_t i) {
    if (i < BUTTONS) b[i >> 3] |= (uint8_t)(1 << (i & 7));
  }
  void hat(uint8_t v) { b[7] = (uint8_t)((b[7] & 0x0F) | v << 4); }
  bool operator==(const Buttons& o) const { return !memcmp(b, o.b, sizeof(b)); }
};

struct Report {
  uint8_t bytes[20];
  void pack(const Buttons& buttons, const uint16_t* axes) {
    memcpy(bytes, buttons.b, 8);
    for (uint8_t i = 0; i < AXES; i += 2) {
      uint8_t* p = bytes + 8 + i / 2 * 3;
      p[0] = (uint8_t)axes[i];
      p[1] = (uint8_t)(axes[i] >> 8 | (axes[i + 1] & 0x0F) << 4);
      p[2] = (uint8_t)(axes[i + 1] >> 4);
    }
  }
};

// Button states waiting to be sent, oldest first, so a quick tap is never lost
// between two radio slots. If the link stalls, the oldest are dropped; every
// entry is a full state, so the PC always ends up right.
class Outbox {
 public:
  void clear() { count_ = 0; }
  bool empty() const { return !count_; }
  const Buttons& front() const { return items_[head_]; }
  void pop() {
    head_ = (uint8_t)((head_ + 1) % SIZE);
    count_--;
  }
  void push(const Buttons& v) {
    if (count_ == SIZE) pop();
    items_[(head_ + count_) % SIZE] = v;
    count_++;
  }

 private:
  static const uint8_t SIZE = 12;
  Buttons items_[SIZE];
  uint8_t head_ = 0;
  uint8_t count_ = 0;
};

}  // namespace fs165
