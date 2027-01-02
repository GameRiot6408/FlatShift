// SPDX-License-Identifier: GPL-3.0-or-later
// Picks the platform and how it reaches the PC: Bluetooth, USB or both.
#pragma once

#include <Arduino.h>

#define FLATSHIFT_VERSION "0.11.0-beta.4"
#define FLATSHIFT_PROTOCOL 3

// Dormant-until-enabled Active FFB engine compiled into the single ESP32-S3 binary
// (0% CPU and 0 pins reserved until enabled in the configurator).
#if defined(FLATSHIFT_HOST) || CONFIG_IDF_TARGET_ESP32S3
#define FS_HAS_FFB 1
#else
#define FS_HAS_FFB 0
#endif

// Hardware Rig Link (UART1 TX/RX for zero-PC-software pedal-to-shifter clutch lockout)
#if defined(FLATSHIFT_HOST) || defined(ARDUINO_ARCH_AVR) || defined(ARDUINO_ARCH_RP2040) || defined(ARDUINO_ARCH_ESP32)
#define FS_HAS_RIGLINK 1
#else
#define FS_HAS_RIGLINK 0
#endif

#if defined(FLATSHIFT_HOST)
#define FS_PLATFORM_HOST
#define FS_HAS_BLE 0
#define FS_HAS_USB 0

#elif defined(ARDUINO_ARCH_ESP32)
#define FS_PLATFORM_ESP32
#include "sdkconfig.h"
#include "soc/soc_caps.h"
#if SOC_BLE_SUPPORTED
#define FS_HAS_BLE 1
#else
#define FS_HAS_BLE 0
#endif
// Only the S2 and S3 can be a USB controller. The USB port on the C3 and C6 is
// fixed in hardware as a serial port, so those use Bluetooth.
#if SOC_USB_OTG_SUPPORTED && !CONFIG_IDF_TARGET_ESP32P4 && !ARDUINO_USB_MODE
#define FS_HAS_USB 1
#define FS_USB_ESP32
#else
#define FS_HAS_USB 0
#endif
#if !FS_HAS_BLE && !FS_HAS_USB
#error "Select Tools > USB Mode > USB-OTG (TinyUSB), then upload again."
#endif

#elif defined(ARDUINO_ARCH_MBED)
#error "Use the 'Raspberry Pi Pico/RP2040/RP2350' core by Earle Philhower, not the Mbed core."

#elif defined(ARDUINO_ARCH_RP2040)
#if !defined(USE_TINYUSB)
#error "Select Tools > USB Stack > Adafruit TinyUSB, then upload again."
#endif
#define FS_PLATFORM_RP2040
#define FS_HAS_BLE 0
#define FS_HAS_USB 1
#define FS_USB_TINYUSB

#elif defined(ARDUINO_ARCH_AVR) && defined(USBCON)
#define FS_PLATFORM_AVR
#define FS_HAS_BLE 0
#define FS_HAS_USB 1
#define FS_USB_PLUGGABLE

#else
#error "Unsupported board. See the README for the list of supported boards."
#endif
