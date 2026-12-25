# giga_retro

Arduino Giga Retro Devkit: retro computer emulators for the Arduino GIGA R1 WiFi with the
GIGA Display Shield, using LVGL. There are two so far: the KIM-1 and the Intel SDK-85.

![The KIM-1 running its counter example](docs/panel.png)
![The SDK-85 running its counter example](docs/sdk85.png)

The KIM-1 emulator covers the MOS Technology KIM-1 (1976): a 1 MHz 6502, 1K of RAM, two 6530s, a
six-digit LED display and the 23-key keypad.

The SDK-85 emulator covers Intel's 8085 design kit (1977): an 8085 at 3.072 MHz, 256 bytes of
RAM, ports and timer in an 8155, and an 8279 with six LED digits and 24 keys.

The emulation cores are C++ ports of the `kim1` and `sdk85` emulators in gtk-rust-retro.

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

Hold the board upright (portrait). It starts on the homepage: tap a computer to open it.
Its **Home** button goes back, which pauses the computer until you open it again.

### KIM-1

The keys are laid out as on the KIM-1:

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

### SDK-85

The keys are laid out as on the SDK-85. A decimal point marks the field that the digits set.

| Key | Does |
|---|---|
| **SUBST MEM** | address, NEXT, then a byte and NEXT for each location |
| **EXAM REG** | a register key, then a new value; NEXT goes to the next register |
| **GO** | address (or none for the PC shown), then EXEC to run |
| **SINGLE STEP** | address (or none), then NEXT for each instruction; EXEC ends |
| **NEXT**, **EXEC** | as above; EXEC ends a command |
| **VECT INTR** | interrupt RST 7.5, which jumps to `$20D4` |
| **RESET** | back to the monitor; RAM is kept |

For example, `SUBST MEM 2000 NEXT 3E NEXT 42 NEXT CF EXEC`, then `GO 2000 EXEC` runs
`MVI A,42H; RST 1` and returns to the monitor.

**Menu** loads the example programs, adds 256 bytes of RAM at `$2800-$28FF`, and sets the SID
input. The light next to the name is the SOD output.

## Loading programs

Open the computer, then send Intel HEX, or KIM-1 paper tape (`;18020000...`), to the serial port as text:

    stty -F /dev/ttyACM0 115200 raw -echo
    cat program.ptp > /dev/ttyACM0

The first record resets the computer and sets the start address, so GO (on the SDK-85, GO and
EXEC) runs the program. A HEX start address record (type 03) overrides it. Anything else sent to the port is typed on the teletype, and what programs print comes back.

The examples' sources are in `programs/`. `programs/build.sh` assembles them into the
firmware: the KIM-1's with gtk-rust-retro's assembler, while the SDK-85's are already HEX files, with
their source as comments.

## Monitor ROMs

### KIM-1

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

### SDK-85

This always uses a built-in monitor, written from the SDK-85 User's Manual (Intel 9800451A). It
stands in for these routines, and calling any other ROM address stops the program with a message:

- **Display and keypad:** `UPDAD` `UPDDT` `OUTPT` `HXDSP` `CLEAR` `RDKBD`, and the segment table
  `DSPTB`
- **Teletype:** `CI` `CO` `CROUT` `NMOUT`
- **Other:** `DELAY`, RST 0 and RST 1, and the interrupt jumps in RAM at `$20C8-$20D6`

The segment wiring and these jumps follow the manual. They differ from gtk-rust-retro's `sdk85`,
so programs that write segments or handle interrupts there need changes here.

The timer interrupts through TRAP, which stops the program, as the real monitor uses it to single
step. The teletype monitor's own commands are not included.

## Tests

`test/run.sh` runs the cores' tests and taps through the front panels on the PC, leaving
pictures of them in `build/host/pictures`. Two more CPU tests run if these are set:

- `M6502_TEST`: Klaus Dormann's `6502_functional_test.bin`
- `TST8080`: the 8080/8085 diagnostic `TST8080.COM`

## Source layout

- `src/mos6502.*`, `src/riot6530.h`, `src/kim1.*`: the KIM-1, independent of Arduino
- `src/i8085.*`, `src/sdk85.*`: the SDK-85, likewise
- `src/tape.*`: paper tape and Intel HEX
- `src/*_ui.*`: the LVGL front panels, sharing the parts in `src/panel.*`
- `src/*_emulator.*`: join those into entries on the homepage
- `src/serial_console.*`: loading and teletype over the serial port
- `src/home.*`: the homepage
- `src/emulator.h`: the interface of an emulator
- `src/widgets.*`: colours and widgets the screens share
- `giga_retro.ino`: display, touch, serial port and the list of emulators

To add a computer, implement `Emulator` and add it to the list in `giga_retro.ino`.
