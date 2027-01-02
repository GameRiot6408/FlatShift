// SPDX-License-Identifier: GPL-3.0-or-later
// Self-describing UI schema stored strictly in Flash (PROGMEM on AVR).
// Zero RAM overhead, zero runtime cost in the button-scanning loop: emitted
// one line per idle tick only when the setup page asks for `schema`.
#pragma once

#include "config.h"
#include "txbuffer.h"

namespace fs165 {

// Emits one JSON schema line and returns the next step index (0 when finished).
// On ESP32-S3, FFB tuning widgets are emitted ONLY when cfg.ffbEnable == 1 so
// non-FFB rigs stay completely clean and uncluttered!
static inline uint8_t writeSchemaLine(TxBuffer<512>& tx, uint8_t idx, const Config& cfg) {
  (void)cfg;
  switch (idx) {
    case 1:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"chips\",\"l\":\"74HC165 chips\",\"v\":[0,1,2,3,4,5,6,7,8],\"m\":{\"0\":\"None\"},\"u\":\"inputs\"}\n"));
      return 2;
    case 2:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"debounce\",\"l\":\"Ignore contact bounce for\",\"u\":\" ms\",\"v\":[2,3,5,8,12,20,30]}\n"));
      return 3;
    case 3:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"tap\",\"l\":\"Encoder and switch taps last\",\"u\":\" ms\",\"v\":[10,15,20,30,50,80]}\n"));
      return 4;
    case 4:
#if FS_HAS_BLE
      tx.print(F("{\"t\":\"sdef\",\"k\":\"power\",\"l\":\"Bluetooth strength\",\"u\":\" dBm\",\"v\":[-6,0,3,6,9]}\n"));
      return 5;
    case 5:
#endif
#if FS_HAS_RIGLINK
      tx.print(F("{\"t\":\"sdef\",\"k\":\"rig_link\",\"l\":\"Hardware Rig Link (TX)\",\"v\":[0,1],\"m\":{\"0\":\"Off\",\"1\":\"Send Pedals to FFB Shifter\"}}\n"));
      return 6;
    case 6:
#endif
#if FS_HAS_FFB
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_en\",\"l\":\"Active FFB Shifter (Dual-775)\",\"b\":1}\n"));
      return cfg.ffbEnable ? 7 : 15;
    case 7:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_prof\",\"l\":\"FFB Car Feel\",\"v\":[0,1,2,3],\"m\":{\"0\":\"City Daily\",\"1\":\"Sports Car\",\"2\":\"Racecar Dogbox (Thonk)\",\"3\":\"ETS2 Truck\"}}\n"));
      return 8;
    case 8:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_gain\",\"l\":\"FFB Force\",\"r\":[0,100,5],\"u\":\"%\"}\n"));
      return 9;
    case 9:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_max\",\"l\":\"Thermal Stall Cap (PLA)\",\"r\":[20,90,5],\"u\":\"%\"}\n"));
      return 10;
    case 10:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_lock\",\"l\":\"Clutch Lockout & Kickout\",\"b\":1}\n"));
      return 11;
    case 11:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_grind\",\"l\":\"Gear Grind (40 Hz)\",\"r\":[0,100,5],\"u\":\"%\"}\n"));
      return 12;
    case 12:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_vib\",\"l\":\"Engine RPM Vibration\",\"r\":[0,100,5],\"u\":\"%\"}\n"));
      return 13;
    case 13:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_seq\",\"l\":\"Active Shift Mode\",\"v\":[0,1],\"m\":{\"0\":\"H-Pattern (7+R)\",\"1\":\"Sequential (Active)\"}}\n"));
      return 14;
    case 14:
      tx.print(F("{\"t\":\"sdef\",\"k\":\"ffb_push\",\"l\":\"Push-Down Layer 2\",\"v\":[0,1,2,3],\"m\":{\"0\":\"Off\",\"1\":\"G29 Reverse\",\"2\":\"All Gears Double\",\"3\":\"Double + Hold Latch\"}}\n"));
      return 15;
    case 15:
#endif
      tx.print(F("{\"t\":\"cdefs\",\"types\":[10,8,9,3,4,5,6,7,2,1]}\n"));
      return 16;
    case 16:
      tx.print(F("{\"t\":\"schema_end\"}\n"));
      return 0;
    default:
      return 0;
  }
}

}  // namespace fs165
