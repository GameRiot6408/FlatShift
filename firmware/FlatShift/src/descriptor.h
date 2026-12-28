// SPDX-License-Identifier: GPL-3.0-or-later
// The controller the PC sees: 32 buttons, one bit each, all at once.
#pragma once

#include "platform.h"

namespace fs165 {

static const uint8_t HID_REPORT_ID = 3;

static const uint8_t HID_DESCRIPTOR[] PROGMEM = {
    0x05, 0x01,           // Usage Page (Generic Desktop)
    0x09, 0x05,           // Usage (Gamepad)
    0xA1, 0x01,           // Collection (Application)
    0x85, HID_REPORT_ID,  //   Report ID
    0x05, 0x09,           //   Usage Page (Button)
    0x19, 0x01,           //   Usage Minimum (1)
    0x29, 0x20,           //   Usage Maximum (32)
    0x15, 0x00,           //   Logical Minimum (0)
    0x25, 0x01,           //   Logical Maximum (1)
    0x75, 0x01,           //   Report Size (1)
    0x95, 0x20,           //   Report Count (32)
    0x81, 0x02,           //   Input (Data, Variable, Absolute)
    0xC0                  // End Collection
};

}  // namespace fs165
