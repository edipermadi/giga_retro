#!/bin/sh
# Tests the emulators and their screens on the PC. Needs gcc, make and LVGL.
#   LVGL_DIR     the LVGL library (default: ~/Arduino/libraries/lvgl)
#   M6502_TEST   Klaus Dormann's 6502_functional_test.bin, to run that too
#   TST8080      the 8080/8085 diagnostic TST8080.COM, likewise
# Pictures of the screens end up in build/host/pictures.
set -eu
cd "$(dirname "$0")/.."
export LVGL_DIR="${LVGL_DIR:-$HOME/Arduino/libraries/lvgl}"
make -s -j"$(nproc)" -f test/host.mk
mkdir -p build/host/pictures

# All at once; each prints its own result.
pids=
for t in test_kim1 test_sdk85 "test_ui build/host/pictures"; do
    build/host/$t &
    pids="$pids $!"
done
status=0
for p in $pids; do wait "$p" || status=1; done
exit $status
