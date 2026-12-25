# giga_retro

Arduino Giga Retro Devkit: retro computer emulators for the Arduino GIGA R1 WiFi with the
GIGA Display Shield, using LVGL. There are seven so far: the KIM-1, Intel's SDK-85 and SDK-86, the
Micro-Professor MPF-1, the TEC-1, Acorn's System 1, and an ARM trainer of our own design.

![The KIM-1 running its counter example](docs/panel.png)
![The SDK-85 running its counter example](docs/sdk85.png)
![The SDK-86 running its counter example](docs/sdk86.png)
![The MPF-1 running its counter example](docs/mpf1.png)
![The TEC-1 running its Invaders example](docs/tec1.png)
![The System 1 stopped at a breakpoint](docs/acorn1.png)
![Stepping through a program on the ARM trainer](docs/armtrainer.png)

The KIM-1 emulator covers the MOS Technology KIM-1 (1976): a 1 MHz 6502, 1K of RAM, two 6530s, a
six-digit LED display and the 23-key keypad.

The SDK-85 emulator covers Intel's 8085 design kit (1977): an 8085 at 3.072 MHz, 256 bytes of
RAM, ports and timer in an 8155, and an 8279 with six LED digits and 24 keys.

The SDK-86 emulator covers Intel's 8086 design kit (1978): an 8086 at 2.46 or 4.9 MHz, 2K of RAM, an
8279 with eight LED digits and 24 keys, an 8251A serial port and two 8255A parallel ports.

The MPF-1 emulator covers Multitech's Micro-Professor (1981): a Z80 at 1.79 MHz, 2K of RAM, six LED
digits and 36 keys, a speaker, a cassette, a Z80 CTC and the outputs of a Z80 PIO. The sound comes out
of the GIGA's 3.5 mm audio jack.

The TEC-1 emulator covers the kit computer of the Australian magazine Talking Electronics (1983): a
Z80, 2K of RAM, six LED digits, 20 keys and a speaker, which also plays on the audio jack.

The System 1 emulator covers Acorn's first computer (1979): a 6502 at 1 MHz, 1K of RAM, and an INS8154
with 128 bytes more and the ports for eight LED digits, 24 keys and a cassette. It has no sound.

The ARM trainer never existed: it is what the KIM-1 might have been with an ARM Cortex-M3. It has the
whole Thumb-2 instruction set of that processor at 1 or 2 MHz, 16K of RAM, eight LED digits, 24 keys, a
serial port and a speaker. The processor is emulated, so a program can't harm the board it runs on.

The KIM-1's, SDK-85's and SDK-86's emulation cores are C++ ports of the `kim1`, `sdk85` and `sdk86`
emulators in gtk-rust-retro.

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
back) while it has control, otherwise the CPU's own.

The panel below that disassembles five instructions around the address on the display, or around the
program counter while a program runs. Tap it to see the teletype, and again to go back. With
**SST** on, each **GO** moves the mark to the next instruction. The monitor's routines and variables
appear by name (`JSR SCANDS`) where the name fits. Bytes that are no documented instruction show as
`.BYTE`. The built-in monitor's routines are not 6502 code, so there the panel only gives their names.

![Stepping through a program in the code panel](docs/kim1_code.png)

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

The lower panel disassembles the code, as on the KIM-1: around the address for **SUBST MEM**, **GO** or
**SINGLE STEP**, or the program's current instruction. All its numbers are hexadecimal, also without an
`H`. Tap it to see the teletype, and again to go back.

**Menu** loads the example programs, adds 256 bytes of RAM at `$2800-$28FF`, and sets the SID
input. The light next to the name is the SOD output.

### SDK-86

The keys are laid out as on the SDK-86. When a dash shows at the left, a digit key starts the command
on the left of its legend. After ER or REG it picks the register on the right.

| Key | Command | Use |
|---|---|---|
| `0` **EB**, `7` **EW** | examine bytes, words | address `,` then a new value or nothing, and `,` for the next |
| `1` **ER** | examine registers | register key, then a new value or nothing, and `,` for the next |
| `2` **GO** | run | `.` or address `.`; with a breakpoint: address `,` breakpoint `.` |
| `3` **ST** | single step | `,` or address `,` and `,` for each instruction |
| `4` **IB**, `8` **IW** | input from a port | port `,` and `,` to read it again |
| `5` **OB**, `9` **OW** | output to a port | port `,` value, and `,` for another value |
| `6` **MV** | move memory | first address `,` last address `,` new address `.` |

- `.` ends a command.
- An address is an offset in CS, or `segment:offset`.
- Values can be sums and differences, such as `100+2F-3`. **REG** and a register key enter that
  register's value.
- **INTR** stops a program, and **SYSTM RESET** goes back to the monitor. Both keep the RAM.

For example, `0 100 , B0 , 42 , CC .`, then `2 100 .` runs `MOV AL,42H; INT 3` and returns to the
monitor. Programs can use the RAM from `0100`.

The lower panel disassembles the code at CS:IP, or where EB and EW are. All its numbers are
hexadecimal. `B[...]` and `W[...]` are bytes and words in memory (`BYTE PTR`, `WORD PTR`), and prefixes
such as `ES:` and `REPE` have a line of their own. Tap the panel to see the teletype, and again to go
back. With the original ROM it always follows CS:IP, and shows `INT 3` at a breakpoint while the program
runs.

**Menu** loads the example programs, adds 2K of RAM at `0800-0FFF`, and sets the 4.9 MHz clock.

### MPF-1

The keys have the original's names in a different arrangement, to fit the screen. The points in the
display show what the digit keys change.

| Key | Use |
|---|---|
| **ADDR**, **DATA** | digits set the address, or the byte there; **+** and **-** go to the next and the last |
| **PC** | shows the program counter |
| **REG** | then a digit key, for the register in its legend; **DATA** to change it |
| **GO**, **STEP** | run from the address on the display, or one instruction |
| **SBR**, **CBR** | set the breakpoint at the address on the display, or clear it |
| **INS**, **DEL** | make room for a byte after this one, or remove this one |
| **MOVE** | start **+** end **+** destination **GO** |
| **RELA** | address of the jump **+** its target **GO** fills in the offset |
| **TAPE WR** | a name of four digits **+** start **+** end **GO** |
| **TAPE RD** | the name **GO** |
| **MONI**, **RS** | stop a program: **MONI** keeps its registers |
| **INTR**, **USER KEY** | for programs: an interrupt, and bit 6 of port 0 |

For example, `ADDR 1800 DATA 3E + 42 + F7`, then `PC GO` runs `LD A,42H; RST 30H` and returns to the
monitor. Programs can use the RAM from `1800` to about `1F00`.

The cassette holds one recording, until the power goes off. As on the original it is slow: 9 seconds
and 16 more for each 256 bytes. The recorder starts and stops by itself.

The lower panel disassembles the code, as on the KIM-1: around the address on the display, or the
program's current instruction. All its numbers are hexadecimal, also without an `H`. Undocumented
instructions show as `undocumented`, except those with the halves of IX and IY.

**Menu** loads the example programs and adds 2K of RAM at `2000-27FF`.

### TEC-1

| Key | Use |
|---|---|
| **0**-**F** | set the byte at the address, or the address after **AD**; the points show which |
| **AD** | to enter an address; **AD** again (or **+**, **-**, **GO**) ends that |
| **+**, **-** | next and last address; hold to repeat |
| **GO** | runs the program at the address |
| **SHIFT** | tap it before another key: with **+** it makes room for a byte, with **-** it removes one |
| **RESET** | stops a program; the RAM keeps its contents |

For example, `RESET 3E + 42 + FF`, then `AD 0900 AD GO` runs `LD A,42H; RST 38H`, which returns to the
monitor. Programs start at `0900` and can use the RAM up to `0FFF`.

The lower panel disassembles the code, as on the MPF-1.

**Menu** loads the example programs, adds 10K of RAM at `1000-37FF`, and halves the clock: the first
boards had a knob for the speed, and their programs expect less than the later crystal's 1.8 MHz.

### System 1

| Key | Use |
|---|---|
| **M** | address **M**, then digits change the byte there |
| **up**, **down** | next and last address |
| **G** | address **G** runs the program there |
| **P** | address **P** sets a breakpoint, or takes it out again |
| **R** | goes on after a breakpoint |
| **S** | first address **S** last address + 1 **S** stores on the cassette |
| **L** | loads from it |
| **RST** | stops a program; the RAM keeps its contents |

Any command key can end an address. For example, `M 0200 M A9 up 77 up 20 up 60 up FE up 4C up 04 up
FF`, then `G 0200 G` shows `77`: it runs `LDA #$77; JSR RDHEXTD; JMP RESTART`. Programs end with that
jump to `FF04`. Not all of page 0 is free: the monitor uses it up to `001F`.

A breakpoint shows A, X, Y and P, and after another key PC and SP. The monitor keeps only one
instruction, so take a breakpoint out before setting the next. The cassette holds one recording, until
the power goes off.

As on the KIM-1, the lower panel disassembles the code: around the address for **M**, **G** or **P**,
the program's current instruction, or the one it stopped at. At a
breakpoint it shows the original instruction, although the memory holds `00` there.

### ARM trainer

The points in the display show what the digit keys change.

| Key | Use |
|---|---|
| **MEM** | digits set the address; then **+** and digits set the halfword (16 bits) there |
| **+**, **-** | next and last halfword, or register |
| **REG** | a digit for the register (its number, or see the legends), then digits change it |
| **GO** | runs from the address just typed, or else goes on from the PC |
| **STEP** | the same for one instruction |
| **STOP** | stops a program |
| **RESET** | stops it, clears the registers and goes to `0100`; the RAM keeps its contents |

For example, `RESET + 2042 + 3001 + DF01 + 4770`, then `MEM 0100 GO` runs this, and shows `43`:

    MOVS R0,#42
    ADDS R0,#1
    SVC  1          show R0
    BX   LR         end

Type a 32-bit instruction as its two halfwords, in the order in which ARM's manual gives them: `F240`,
`1234` is `MOVW R2,#134`. `BE00`, a `BKPT`, makes a breakpoint; **GO** and **STEP** go on after it. A
program also stops, with the reason on the status line, at an undefined instruction, where there is no
memory, or if it jumps to an even address, which on a Cortex-M means ARM code that it can't run.

Programs start at `0100` and can use the RAM from `0000` to `3FFF`; the stack begins at its end. These
routines take their argument and return their result in R0:

| Call | Does |
|---|---|
| `SVC 0` | ends the program |
| `SVC 1` | shows R0 as eight hexadecimal digits |
| `SVC 2` | waits for a key: `00`-`0F`, `10` MEM, `11` REG, `12` STEP, `13` GO, `14` -, `15` + |
| `SVC 3` | sends a character to the serial port |
| `SVC 4` | returns a received character, or `FFFFFFFF` |
| `SVC 5` | waits for R0 milliseconds |

The hardware is at these addresses. All but the digits are 32-bit words:

| Address | |
|---|---|
| `40000000`-`40000007` | the digits from the left, a byte each: bit 0 is segment a, bit 7 the point |
| `40000008` | a key's code, or `FFFFFFFF` |
| `4000000C` | the serial port: a character, or `FFFFFFFF`; writing sends one |
| `40000010` | the speaker, in bit 0 |
| `40000014` | the time in microseconds |

The lower panel disassembles the code, as on the SDK-86. All its numbers are hexadecimal, except in the
registers' names. In an IT block it leaves out the conditions, and `MOVS` and the like don't change the
flags there. Tap it to see the teletype, and again to go back.

There are no interrupts or exceptions: SVC and faults go to the trainer's monitor, and WFI and WFE wait
for up to a millisecond. **Menu** loads the example programs and sets the 2 MHz clock.

## Loading programs

Open the computer, then send Intel HEX, or KIM-1 paper tape (`;18020000...`), to the serial port as text:

    stty -F /dev/ttyACM0 115200 raw -echo
    cat program.ptp > /dev/ttyACM0

The first record resets the computer and sets the start address, so GO (on the SDK-85, GO and
EXEC) runs the program. HEX records can
also set the start address (type 03) and, for the SDK-86, the segment (types 02 and 04). Anything else sent to the port is typed on the teletype, and what programs print comes back.

The examples' sources are in `programs/`. `programs/build.sh` assembles them into the
firmware: the KIM-1's with gtk-rust-retro's assembler, the SDK-85's are already HEX files with their
source as comments, the SDK-86's and the ARM trainer's use the GNU assemblers, and the
MPF-1's and TEC-1's `programs/z80asm.py`.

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

### SDK-86

Without a ROM, a built-in monitor takes the place of the keypad monitor. It was written from the
original's code and does the same for every key, with three exceptions. Stepping an `INT 3` stops the
program, where the original steps into its own ROM. It needs less of the program's stack. And there
is no ROM to look at: `FE000-FFFFF` reads as `FF`.

To use the original, put its 8K in `roms/sdk86.bin` (`FE000-FFFFF`, so with the ROMs that begin at
`FE000` first) and build again. That includes the serial monitor: `2 FE00:0 .` starts it on the
teletype. It drops characters that arrive while it echoes, so type at normal speed.

The display follows the manual and the original ROM: digits are numbered from the right in the
8279's memory, and `+` and `-` have codes 13h and 12h. In gtk-rust-retro's `sdk86` these are the
other way round, so programs that write digits or read those keys need changes here.

### MPF-1

Without a ROM, a built-in monitor takes its place. It was written from the original's published
listing: the keys do the same, and its variables and subroutines (`SCAN`, `SCAN1`, `HEX7`, `HEX7SG`,
`RAMCHK`, `TONE`, `TONE1K`, `TONE2K`) are at the same addresses. Of the ROM, programs can only read
the tables from `077B`.

To use the original, put its 2K in `roms/mpf1.bin` and build again. The 4K ROM of the MPF-1B also
works. It has Tiny BASIC at `0800`, but the keys don't show its legends.

Nothing is connected to the PIO's pins and the CTC's trigger inputs, and the PIO never interrupts.

### TEC-1

The built-in monitor is a new one, in `programs/tec1/monitor.asm`, where its calls are described. It
uses the `RST` calls and addresses of the later original monitors, so the magazine's programs for
`0900` run on it unless they need more hardware.

To use an original, put its 2K in `roms/tec1.bin` and build again. MON-1, MON-1B, MON-2 and JMON work;
for JMON's utilities, append their 2K. MON-1 has programs start at `0800`, and has games built in: `AD
0008 GO GO` starts Invaders, best with the slow clock.

There is no LCD, 8x8 display, cassette interface or single-step hardware.

### System 1

The built-in monitor is a new one, in `programs/acorn1/monitor.asm`. Its variables and subroutines are
at the addresses in the original's manual, so programs written for that run on it. To use the original,
put its 512 bytes in `roms/acorn1.bin` and build again.

## Tests

`test/run.sh` runs the cores' tests and taps through the front panels on the PC, leaving
pictures of them in `build/host/pictures`. The 8086's and ARM's disassemblers are compared
with `objdump` and `arm-none-eabi-objdump`, and the Cortex-M3 with QEMU's on 50,000 random instructions
(others with `CORTEXM3_SEED`), if those are installed (`qemu-system-arm`, `binutils-arm-none-eabi`). More tests run if these are set:

- `M6502_TEST`: Klaus Dormann's `6502_functional_test.bin`
- `TST8080`: the 8080/8085 diagnostic `TST8080.COM`
- `SDK86_ROM`: a dump of the SDK-86's ROM (or put it in `roms/sdk86.bin`). The tests then press the
  same random keys on the original and the built-in monitor and compare them. `SDK86_SEED` picks
  other keys.
- `MPF1_ROM`, `MPF1_SEED`: the same for the MPF-1 (or put it in `roms/mpf1.bin`)
- `TEC1_ROM`: dumps of the TEC-1's monitors, to run the example programs with
- `ACORN1_ROM`, `ACORN1_SEED`: compare the System 1's monitors, as for the MPF-1
- `ZEXALL`: the Z80 exerciser `ZEXALL.COM` or `ZEXDOC.COM`; about a minute on eight cores

## Source layout

- `src/mos6502.*`, `src/riot6530.h`, `src/kim1.*`: the KIM-1, independent of Arduino
- `src/disassembler.*`, `src/disasm*.cpp`: the disassembly in the code panels
- `src/i8085.*`, `src/sdk85.*`: the SDK-85, likewise
- `src/i8086.*`, `src/sdk86.*`: the SDK-86, likewise
- `src/z80.*`, `src/mpf1*`: the MPF-1, likewise; `src/z80ctc.*`, `src/cassette.*` and `src/speaker.*`
  are its parts
- `src/tec1*`: the TEC-1; `src/tec1_monitor.cpp` is generated by `programs/build.sh`
- `src/acorn1*`: the System 1; `src/acorn1_monitor.cpp` is generated, too
- `src/cortexm3.*`, `src/armtrainer*`: the ARM trainer
- `src/audio.*`: sound on the GIGA's audio jack
- `src/i8279.*`: the keyboard and display controller of both SDKs
- `src/tape.*`: paper tape and Intel HEX
- `src/*_ui.*`: the LVGL front panels, sharing the parts in `src/panel.*`
- `src/*_emulator.*`: join those into entries on the homepage
- `src/serial_console.*`: loading and teletype over the serial port
- `src/home.*`: the homepage
- `src/emulator.h`: the interface of an emulator
- `src/widgets.*`: colours and widgets the screens share
- `giga_retro.ino`: display, touch, serial port and the list of emulators

To add a computer, implement `Emulator` and add it to the list in `giga_retro.ino`.
