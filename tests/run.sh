#!/bin/sh
# Build and run the firmware tests on a PC (needs g++).
set -e
cd "$(dirname "$0")/.."
mkdir -p tests/build
g++ -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -DFLATSHIFT_HOST -Itests/native/mock -Ifirmware/FlatShift/src tests/native/test_firmware.cpp -o tests/build/test_firmware
tests/build/test_firmware
g++ -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined \
  -DFLATSHIFT_HOST -DFLATSHIFT_FFB=1 -Itests/native/mock -Ifirmware/FlatShift/src tests/native/test_firmware.cpp -o tests/build/test_firmware_ffb
tests/build/test_firmware_ffb
