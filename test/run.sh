#!/bin/sh
# Tests the emulators and their screens on the PC. Needs gcc, make and LVGL.
#   LVGL_DIR     the LVGL library (default: ~/Arduino/libraries/lvgl)
#   M6502_TEST   Klaus Dormann's 6502_functional_test.bin, to run that too
#   TST8080      the 8080/8085 diagnostic TST8080.COM, likewise
#   SDK86_ROM    a dump of the SDK-86's 8K of ROM, to compare its keypad monitor
#                with the built-in one (default: roms/sdk86.bin if it exists).
#                SDK86_SEED changes the random keys.
#   MPF1_ROM     the same for the MPF-1's monitor, 2K or 4K (default:
#                roms/mpf1.bin if it exists), with MPF1_SEED
#   TEC1_ROM     dumps of TEC-1 monitors, separated by spaces, to try the example
#                programs with (default: roms/tec1.bin if it exists)
#   ACORN1_ROM   a dump of the System 1's monitor, to compare the built-in one with
#                (default: roms/acorn1.bin if it exists), with ACORN1_SEED
#   ZEXALL       the Z80 exerciser ZEXALL.COM or ZEXDOC.COM, to run that too;
#                about a minute on eight cores
# Pictures of the screens end up in build/host/pictures.
set -eu
cd "$(dirname "$0")/.."
export LVGL_DIR="${LVGL_DIR:-$HOME/Arduino/libraries/lvgl}"
make -s -j"$(nproc)" -f test/host.mk
mkdir -p build/host/pictures
[ -n "${SDK86_ROM:-}" ] || [ ! -f roms/sdk86.bin ] || export SDK86_ROM=roms/sdk86.bin
[ -n "${MPF1_ROM:-}" ] || [ ! -f roms/mpf1.bin ] || export MPF1_ROM=roms/mpf1.bin
[ -n "${TEC1_ROM:-}" ] || [ ! -f roms/tec1.bin ] || export TEC1_ROM=roms/tec1.bin
[ -n "${ACORN1_ROM:-}" ] || [ ! -f roms/acorn1.bin ] || export ACORN1_ROM=roms/acorn1.bin

# All at once; each prints its own result.
pids=
(build/host/test_disasmz80 build/host/z80.txt && python3 -B test/reassemble.py build/host/z80.txt programs) &
pids="$pids $!"
(cd build/host && ./test_disasm8085 8085.txt 8085z80.txt && python3 -B ../../test/compare8085.py 8085.txt 8085z80.txt) &
pids="$pids $!"
if command -v objdump >/dev/null; then
    (build/host/test_disasm8086 build/host/8086.txt && python3 -B test/compare8086.py build/host/8086.txt) &
else
    build/host/test_disasm8086 &
fi
pids="$pids $!"
for t in test_kim1 test_sdk85 test_sdk86 test_mpf1 test_tec1 test_acorn1 "test_ui build/host/pictures"; do
    build/host/$t &
    pids="$pids $!"
done
if [ -n "${ZEXALL:-}" ]; then # its 67 tests, spread over all but two cores
    jobs=$(($(nproc) > 3 ? $(nproc) - 2 : 1))
    if seq 0 66 | xargs -P $jobs -I{} build/host/test_z80 "$ZEXALL" {} >build/host/zexall.txt; then
        echo "z80: all of ZEXALL's tests passed"
    else
        grep ERROR build/host/zexall.txt
        false
    fi &
    pids="$pids $!"
fi
status=0
for p in $pids; do wait "$p" || status=1; done
exit $status
