#!/bin/sh
# Compiles the firmware with the project's LVGL settings.
#   ./build.sh                 compile
#   ./build.sh /dev/ttyACM0    compile and upload
# Includes the original monitor ROM if roms/ holds a dump of it (see README.md).
# ARDUINO_CLI overrides the arduino-cli command.
set -eu
cd "$(dirname "$0")"
IDE_CLI=/opt/arduino-ide/resources/app/lib/backend/resources/arduino-cli
if [ -z "${ARDUINO_CLI:-}" ]; then
    ARDUINO_CLI=arduino-cli
    command -v arduino-cli >/dev/null || [ ! -x $IDE_CLI ] || ARDUINO_CLI=$IDE_CLI
fi
FQBN=arduino:mbed_giga:giga
OUT=$PWD/build/firmware
GEN=$PWD/build/generated

mkdir -p "$GEN"
python3 -I roms/make_header.py "$GEN/kim1_rom.h"
"$ARDUINO_CLI" compile -b $FQBN --build-path "$OUT" \
    --build-property "build.extra_flags=\"-I$PWD/src\" \"-I$GEN\" -DLV_CONF_PATH=<kim_lv_conf.h>" .
[ $# -eq 0 ] || "$ARDUINO_CLI" upload -b $FQBN -p "$1" --input-dir "$OUT" .
