// SPDX-License-Identifier: GPL-3.0-or-later
// Bluetooth Low Energy controller, tuned for low delay and for staying
// connected:
//  - asks for the shortest interval Bluetooth allows (7.5 ms), and keeps asking
//    if the PC picks a slow one
//  - rides out up to 3 s of interference before giving the connection up
//  - advertises again at once after any drop, for as long as it takes
//  - drops connections that never finish pairing, so it cannot get stuck
#pragma once

#include "report.h"

#if FS_HAS_BLE

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>

namespace fs165 {

class BleLink : public NimBLEServerCallbacks, public NimBLECharacteristicCallbacks {
 public:
  void begin(int8_t power, const Report& idle, const char* name = "FlatShift") {
    const char* label = (name && name[0]) ? name : "FlatShift";
    NimBLEDevice::init(label);
    NimBLEDevice::setPower(power);
    NimBLEDevice::setSecurityAuth(true, false, true);  // bond, no PIN, secure
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

    NimBLEServer* server = NimBLEDevice::createServer();
    server->setCallbacks(this, false);
    server->advertiseOnDisconnect(true);

    static NimBLEHIDDevice hid(server);
    hid.setManufacturer("FlatShift");
    hid.setPnp(0x01, 0x02E5, 0xF165, 0x0100);
    hid.setHidInfo(0x00, 0x02);  // normally connectable
    hid.setReportMap(const_cast<uint8_t*>(HID_DESCRIPTOR), sizeof(HID_DESCRIPTOR));
    input_ = hid.getInputReport(HID_REPORT_ID);
    input_->setCallbacks(this);
    input_->setValue(idle.bytes, sizeof(idle.bytes));
    hid.setBatteryLevel(100);
    server->start();
    server_ = server;

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->setAppearance(HID_GAMEPAD);
    adv->addServiceUUID(hid.getHidService()->getUUID());
    adv->setName(label);
    adv->setMinInterval(32);  // 20 ms: found quickly after a drop
    adv->setMaxInterval(48);
    adv->start();
  }

  void poll(uint32_t nowMs) {
    if (!server_) return;
    if (!connected_) {
      // Normally restarted by the library; make sure of it.
      if (nowMs - checkedMs_ < 1000) return;
      checkedMs_ = nowMs;
      if (!NimBLEDevice::getAdvertising()->isAdvertising()) NimBLEDevice::startAdvertising();
      return;
    }
    if (fresh_) {
      fresh_ = false;
      sinceMs_ = checkedMs_ = nowMs;
      asks_ = 0;
    }
    if (!ready()) {
      if (nowMs - sinceMs_ > PAIR_TIMEOUT_MS) {
        sinceMs_ = nowMs;
        server_->disconnect(handle_);
      }
      return;
    }
    // Wait a moment after connecting: the PC is busy reading the services.
    const uint32_t wait = asks_ == 0 ? 1000 : asks_ < 4 ? 4000 : 30000;
    if (interval_ > FAST_ENOUGH && nowMs - checkedMs_ >= wait) {
      checkedMs_ = nowMs;
      // Alternate, because some PCs only accept a range.
      server_->updateConnParams(handle_, 6, (asks_ & 1) ? 12 : 6, 0, SUPERVISION_TIMEOUT);
      if (asks_ < 255) asks_++;
    }
  }

  bool connected() const { return connected_; }
  bool ready() const { return connected_ && encrypted_ && subscribed_; }
  uint16_t interval() const { return connected_ ? interval_ : 0; }  // x 1.25 ms
  uint16_t drops() const { return drops_; }
  uint16_t lastReason() const { return reason_; }

  // Fails without waiting when the radio queue is full.
  bool send(const Report& r) { return input_->notify(r.bytes, sizeof(r.bytes), handle_); }

  void setPower(int8_t power) { NimBLEDevice::setPower(power); }

  void forget() {
    if (connected_) server_->disconnect(handle_);
    NimBLEDevice::deleteAllBonds();
  }

  // ---- called from the Bluetooth task: only set flags ---------------------

  void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
    handle_ = info.getConnHandle();
    interval_ = info.getConnInterval();
    encrypted_ = false;
    subscribed_ = false;
    fresh_ = true;
    connected_ = true;
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int reason) override {
    connected_ = false;
    encrypted_ = false;
    subscribed_ = false;
    reason_ = (uint16_t)reason;
    drops_ = (uint16_t)(drops_ + 1);
  }
  void onAuthenticationComplete(NimBLEConnInfo& info) override {
    encrypted_ = info.isEncrypted();
    if (!info.isEncrypted()) server_->disconnect(info.getConnHandle());
  }
  void onConnParamsUpdate(NimBLEConnInfo& info) override { interval_ = info.getConnInterval(); }
  void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo& info, uint16_t value) override {
    if (info.isEncrypted()) encrypted_ = true;
    subscribed_ = value & 1;
  }

 private:
  static const uint16_t FAST_ENOUGH = 9;             // 11.25 ms
  static const uint16_t SUPERVISION_TIMEOUT = 300;   // 3 s
  static const uint32_t PAIR_TIMEOUT_MS = 30000;

  NimBLEServer* volatile server_ = nullptr;
  NimBLECharacteristic* input_ = nullptr;
  volatile uint16_t handle_ = 0;
  volatile uint16_t interval_ = 0;
  volatile uint16_t drops_ = 0;
  volatile uint16_t reason_ = 0;
  volatile bool connected_ = false;
  volatile bool encrypted_ = false;
  volatile bool subscribed_ = false;
  volatile bool fresh_ = false;
  uint32_t sinceMs_ = 0;
  uint32_t checkedMs_ = 0;
  uint8_t asks_ = 0;
};

}  // namespace fs165

#endif
