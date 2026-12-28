// SPDX-License-Identifier: GPL-3.0-or-later
// Wired USB controller, on boards whose USB port can be one.
#pragma once

#include "report.h"

#if FS_HAS_USB

#if defined(FS_USB_PLUGGABLE)
#include <HID.h>
#elif defined(FS_USB_TINYUSB)
#include <Adafruit_TinyUSB.h>
#elif defined(FS_USB_ESP32)
#include "USB.h"
#include "USBHID.h"
#endif

namespace fs165 {

#if defined(FS_USB_PLUGGABLE)

class UsbLink {
 public:
  UsbLink() {  // before the core attaches USB, so not in begin()
    static HIDSubDescriptor node(HID_DESCRIPTOR, sizeof(HID_DESCRIPTOR));
    HID().AppendDescriptor(&node);
  }
  void begin() {}
  void poll() {}
  bool ready() { return USBDevice.configured() && !USBDevice.isSuspended(); }
  bool send(const Report& r) { return HID().SendReport(HID_REPORT_ID, r.bytes, sizeof(r.bytes)) > 0; }
};

#elif defined(FS_USB_TINYUSB)

class UsbLink {
 public:
  void begin() {
    if (!TinyUSBDevice.isInitialized()) TinyUSBDevice.begin(0);
    TinyUSBDevice.setProductDescriptor("FlatShift Wheel");
    usb_.setPollInterval(1);
    usb_.setReportDescriptor(HID_DESCRIPTOR, sizeof(HID_DESCRIPTOR));
    usb_.begin();
    if (TinyUSBDevice.mounted()) {  // seen already, without the controller
      TinyUSBDevice.detach();
      delay(10);
      TinyUSBDevice.attach();
    }
  }
  void poll() {
#ifdef TINYUSB_NEED_POLLING_TASK
    TinyUSBDevice.task();
#endif
  }
  bool ready() { return TinyUSBDevice.mounted() && !TinyUSBDevice.suspended(); }
  bool send(const Report& r) { return usb_.ready() && usb_.sendReport(HID_REPORT_ID, r.bytes, sizeof(r.bytes)); }

 private:
  Adafruit_USBD_HID usb_;
};

#elif defined(FS_USB_ESP32)

class UsbLink : public USBHIDDevice {
 public:
  UsbLink() {
    static bool added = false;
    if (!added) {
      added = true;
      hid_.addDevice(this, sizeof(HID_DESCRIPTOR));
    }
  }
  uint16_t _onGetDescriptor(uint8_t* buffer) override {
    memcpy(buffer, HID_DESCRIPTOR, sizeof(HID_DESCRIPTOR));
    return sizeof(HID_DESCRIPTOR);
  }
  void begin() {
    hid_.begin();
    USB.productName("FlatShift Wheel");
    USB.begin();
  }
  void poll() {}
  bool ready() { return (bool)USB && hid_.ready(); }
  bool send(const Report& r) { return hid_.SendReport(HID_REPORT_ID, r.bytes, sizeof(r.bytes), 5); }

 private:
  USBHID hid_;
};

#endif

}  // namespace fs165

#endif
