# giga_retro

Arduino Giga Retro Devkit: a KIM-1 emulator for the Arduino GIGA R1 WiFi with the
GIGA Display Shield, using LVGL.

![The front panel running the counter example](docs/panel.png)

It emulates the MOS Technology KIM-1 (1976): a 1 MHz 6502, 1K of RAM, two 6530s, a
six-digit LED display and the 23-key keypad. The emulation core is a C++ port of the
`kim1` emulator in gtk-rust-retro.

## Build and flash

    arduino-cli core install arduino:mbed_giga
    arduino-cli lib install lvgl Arduino_GigaDisplayTouch
    ./build.sh                 # compile
    ./build.sh /dev/ttyACM0    # compile and upload

Use `build.sh`, not the IDE's build button: it selects the project's own LVGL settings
(`src/kim_lv_conf.h`). Without `arduino-cli` on the PATH it uses the one inside the
Arduino IDE in `/opt/arduino-ide`. Written for LVGL 9.6.0 and GIGA core 4.6.0.

If the upload cannot find the board, double-press RST to start the bootloader. A red LED
that blinks once a second means that the display shield was not found.

## Use

Hold the board upright (portrait). The keys are laid out as on the KIM-1:

| Key | Does |
|---|---|
| **AD**, **DA** | digits now set the address, or the byte at it |
| **+** | next address |
| **GO** | run from the address shown |
| **ST** | stop the program and show where it was |
| **RS** | reset |
| **PC** | go back to the address where the program stopped |
| **SST** | single-step switch: GO runs one instruction |

For example, `AD 0200 DA A9 + 42 + 00`, then `AD 0200 GO` runs `LDA #$42; BRK`.

The panel under the display shows the registers: the ones the monitor saved (and GO loads
back) while it has control, otherwise the CPU's own. Tap it to see the teletype.

**Menu** loads the example programs and adds 4K of RAM at `$0400-$13FF`.

## Loading programs

Send KIM-1 paper tape (`;18020000...`) or Intel HEX to the serial port as text:

    stty -F /dev/ttyACM0 115200 raw -echo
    cat program.ptp > /dev/ttyACM0

The first record resets the KIM-1 and sets the address, so GO runs the program. Anything
else sent to the port is typed on the teletype, and what programs print comes back.

The examples' sources are in `programs/`. `programs/build.sh` assembles them into the
firmware with gtk-rust-retro's assembler.

## Monitor ROM

The original ROM is not included. Without it a built-in monitor runs the keypad and stands
in for these routines; calling any other ROM address stops the program with a message:

- **Display and keypad:** `SCAND` `SCANDS` `CONVD` `AK` `KEYIN` `GETKEY`, and the segment
  table at `$1FE7`
- **Teletype:** `OUTCH` `OUTSP` `CRLF` `PRTBYT` `PRTPNT` `GETCH`
- **Other:** `INCPT` `SAVE` `RESET` `START`

To use the original, put a dump in `roms/` and build again: either `kim1.bin` (2048 bytes,
`$1800-$1FFF`), or `6530-002.bin` (1024 bytes, `$1C00`) with an optional `6530-003.bin`
(`$1800`). This is untested, for lack of a dump. The teletype then does nothing, because the
ROM drives it bit by bit, which isn't emulated.

ST and BRK need vectors at `$17FA` and `$17FE` that the real board's users had to key in.
Here they are set at power-on.

## Tests

`test/run.sh` runs the core's tests and taps through the front panel on the PC, leaving
pictures of it in `build/host/pictures`. Set `M6502_TEST` to Klaus Dormann's
`6502_functional_test.bin` to run that on the CPU as well.

## Source layout

- `src/mos6502.*`, `src/riot6530.h`, `src/kim1.*`: the machine, independent of Arduino
- `src/tape.*`: paper tape and Intel HEX
- `src/ui.*`: the LVGL front panel
- `giga_retro.ino`: display, touch and serial port
