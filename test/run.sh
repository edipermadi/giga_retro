#!/bin/sh
# Tests the emulator and its front panel on the PC. Needs gcc, make and LVGL.
#   LVGL_DIR     the LVGL library (default: ~/Arduino/libraries/lvgl)
#   M6502_TEST   Klaus Dormann's 6502_functional_test.bin, to run that too
# The panel's pictures end up in build/host. LVGL is only compiled once.
set -eu
cd "$(dirname "$0")/.."
LVGL_DIR=${LVGL_DIR:-$HOME/Arduino/libraries/lvgl}
B=build/host
CORE="src/mos6502.cpp src/kim1.cpp src/tape.cpp src/programs.cpp"
CXXFLAGS="-std=c++14 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover"
LV="-Isrc -I$LVGL_DIR -DLV_CONF_PATH=<kim_lv_conf.h>"
mkdir -p $B/pictures

g++ $CXXFLAGS test/test_core.cpp $CORE -o $B/test_core &
core=$!
make -s -j"$(nproc)" -f test/lvgl.mk B=$B/lvgl LVGL_DIR="$LVGL_DIR"
g++ $CXXFLAGS $LV test/test_ui.cpp src/ui.cpp $CORE $B/lvgl/liblvgl.a -o $B/test_ui
wait $core

$B/test_core &
core=$!
$B/test_ui $B/pictures
wait $core
