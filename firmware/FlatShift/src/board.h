// SPDX-License-Identifier: GPL-3.0-or-later
// Which pins each board can use for the shift registers, and the defaults.
#pragma once

#include "platform.h"

namespace fs165 {

struct Pins {
  uint8_t data;  // MISO: Q7 / QH of the first 74HC165
  uint8_t clk;   // SCK: CLK of every chip
  uint8_t load;  // CS: SH/LD of every chip
};

#if defined(FS_PLATFORM_AVR)

#define FS_BOARD_NAME "ATmega32U4"
#define FS_PIN_PREFIX "D"
#define FS_CAN_FIND 0  // needs pull-downs, which this chip does not have
static const Pins DEFAULT_PINS = {14, 15, 10};
static const uint8_t PINS[] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 14, 15, 16, 18, 19, 20, 21};
static const uint8_t ADC_PINS[] = {18, 19, 20, 21, 4, 6, 8, 9, 10};
static inline bool boardPullUp(uint8_t) { return false; }

#elif defined(FS_PLATFORM_RP2040)

#if defined(PICO_RP2350)
#define FS_BOARD_NAME "RP2350"
#else
#define FS_BOARD_NAME "RP2040"
#endif
#define FS_PIN_PREFIX "GP"
#define FS_CAN_FIND 1
static const Pins DEFAULT_PINS = {16, 18, 17};
static const uint8_t PINS[] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12,
                               13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 26, 27, 28};
static const uint8_t ADC_PINS[] = {26, 27, 28};
static inline bool boardPullUp(uint8_t) { return false; }

#else

#define FS_PIN_PREFIX "GPIO"
#define FS_CAN_FIND 1
// Pins for flash, USB and the boot mode are left out unless noted.
#if defined(FS_PLATFORM_HOST) || CONFIG_IDF_TARGET_ESP32C3
#define FS_BOARD_NAME "ESP32-C3"
static const Pins DEFAULT_PINS = {5, 4, 7};
static const uint8_t ADC_PINS[] = {0, 1, 2, 3, 4};
#if defined(FS_PLATFORM_HOST) || ARDUINO_USB_CDC_ON_BOOT
static const uint8_t PINS[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 20, 21};
#else  // 20 and 21 are the serial port
static const uint8_t PINS[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
#endif
// Boards fit pull-ups on these, so a high level there proves nothing.
static inline bool boardPullUp(uint8_t p) { return p == 2 || p == 8 || p == 9; }
#elif CONFIG_IDF_TARGET_ESP32C6
#define FS_BOARD_NAME "ESP32-C6"
static const Pins DEFAULT_PINS = {20, 21, 18};
static const uint8_t ADC_PINS[] = {0, 1, 2, 3, 4, 5, 6};
static const uint8_t PINS[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14, 15, 18, 19, 20, 21, 22, 23};
static inline bool boardPullUp(uint8_t p) { return p == 8 || p == 9; }
#elif CONFIG_IDF_TARGET_ESP32S3
#define FS_BOARD_NAME "ESP32-S3"
#if FLATSHIFT_FFB
// Reserve BTS7960 PWM/EN (4,5,6,7,15,16), dual AS5600 I2C (8,9,10,11), Layer 2 switch (12), SimHub UART (17,18).
// Remaining GPIOs stay free for an analog Handbrake (GPIO 1/2) and extra wheel/shifter buttons!
static const Pins DEFAULT_PINS = {13, 14, 21};
static const uint8_t ADC_PINS[] = {1, 2};
static const uint8_t PINS[] = {1, 2, 13, 14, 21, 38, 39, 40, 41, 42, 47, 48};
#else
static const Pins DEFAULT_PINS = {13, 12, 10};
static const uint8_t ADC_PINS[] = {1, 2, 4, 5, 6, 7, 8, 9, 10};
static const uint8_t PINS[] = {1,  2,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                               16, 17, 18, 21, 38, 39, 40, 41, 42, 47, 48};
#endif
static inline bool boardPullUp(uint8_t) { return false; }
#elif CONFIG_IDF_TARGET_ESP32S2
#define FS_BOARD_NAME "ESP32-S2"
static const Pins DEFAULT_PINS = {13, 12, 10};
static const uint8_t ADC_PINS[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
static const uint8_t PINS[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                               16, 17, 18, 21, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42};
static inline bool boardPullUp(uint8_t) { return false; }
#elif CONFIG_IDF_TARGET_ESP32
#define FS_BOARD_NAME "ESP32"
static const Pins DEFAULT_PINS = {19, 18, 5};
static const uint8_t ADC_PINS[] = {32, 33, 34, 35, 36, 39};  // 34 and up only read analog
static const uint8_t PINS[] = {4, 5, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};
static inline bool boardPullUp(uint8_t p) { return p == 5; }
#else
#error "This ESP32 variant is not supported yet. See the README."
#endif

#endif

static inline bool pinAllowed(uint8_t p) {
  for (uint8_t i = 0; i < sizeof(PINS); i++)
    if (PINS[i] == p) return true;
  return false;
}

static inline bool pinAnalog(uint8_t p) {
  for (uint8_t i = 0; i < sizeof(ADC_PINS); i++)
    if (ADC_PINS[i] == p) return true;
  return false;
}

}  // namespace fs165
