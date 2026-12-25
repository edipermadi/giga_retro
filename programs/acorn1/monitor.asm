; The Acorn System 1 emulator's own monitor. It was written for this project,
; and does what the manual says of the original: the same keys, variables and
; subroutines, at the same addresses from $FE00, so that programs written for
; the original run on it. The original's 512 bytes repeat from $F800, where
; this one keeps most of its code.

MAP     = $00           ; the addresses for M, G, P and S
GAP     = $02
FAP     = $06
TAP     = $08
REGA    = $0A           ; the registers after a break
REGX    = $0B
REGY    = $0C
KEY     = $0D           ; the last key; P after a break
REPEAT  = $0E           ; bit 7 clear: DISPLAY shows the digits once and returns this
EXEC    = $0F           ; bit 7 set: no key; $40: maybe one; otherwise the key that was taken
D       = $10           ; the display: eight digits from the left
SAVED   = $18           ; what was at the breakpoint
COL     = $19           ; the column of the key in EXEC
TEMP    = $1A
RECAL   = $1B           ; how far the PC is off after a break
USERNMI = $1C
USERIRQ = $1E
STACK   = $0100
PORTA   = $0E20
PORTB   = $0E21
DDRA    = $0E22
DDRB    = $0E23

        *= $F800
; --- Display and keyboard ---
scan    STX TEMP
again   LDX #7
        STX DDRA
column  LDY D,X
        STY PORTB
        STX PORTA       ; lights the digit and selects the keys
        LDY #0
        LDA PORTA
        AND #$3F        ; three rows, low for a key, and the column
        BIT EXEC
        BMI newkey
        CPX COL
        BNE pause
        CMP #$38
        BCS gone
        CMP EXEC
        BEQ pause       ; it was taken already
        STA EXEC        ; seen twice, so it counts
        EOR #$38        ; the rows become $20 (0-7), $10 (commands), $08 (8-F)
        JMP took
gone    LDA #$80
        BNE setexec
newkey  CMP #$38
        BCS pause
        STX COL
        LDA #$40
setexec STA EXEC
pause   NOP             ; 256 times 11 cycles
        NOP
        NOP
        DEY
        BNE pause
        DEX
        BPL column
        LDA REPEAT
        BMI again
took    AND #$1F
        STA KEY
        CMP #$10        ; carry for a command
        STY PORTB
        LDX TEMP
        RTS

; Shows the four bytes that end at X
quad    LDY #6
quads   LDA 0,X
        JSR two
        DEX
        DEY
        DEY
        BPL quads
        JMP DISPLAY

; Shows A as two digits at Y and Y+1
two     PHA
        LSR A
        LSR A
        LSR A
        LSR A
        JSR one
        PLA
        INY
        JSR one
        DEY
        RTS

one     STY TEMP
        AND #$0F
        TAY
        LDA FONT,Y
        LDY TEMP
        STA D,Y
        RTS

; Shows the address at X from Y-2
pair    LDA 0,X
        JSR two
        DEY
        DEY
        LDA 1,X
        JMP two

; Takes digits for the address at X until a command key
fetch   JSR QHEXTD1
        JSR DISPLAY
        BCS fetched
        LDY #4
fetch1  ASL 0,X
        ROL 1,X
        DEY
        BNE fetch1
        ORA 0,X
        STA 0,X
        JMP fetch
fetched RTS

; --- The commands ---
start   LDX #$FF
        TXS
        STX DDRB
        STX REPEAT
dots    LDA #$80
        STA EXEC
        LDX #8
dots1   STA D-1,X
        DEX
        BNE dots1
        JMP RESTART

; X still points to the address of the last command, for the arrows.
nextkey JSR DISPLAY
entry   BCC dots
command AND #7
        ASL A
        TAY
        LDA table+1,Y
        PHA
        LDA table,Y
        PHA
        RTS
table   .WORD modify-1, go-1, point-1, store-1, load-1, resume-1, up-1, down-1

; The first four show their letter and take an address.
ask     TYA
        TAX
        LDA prompts,Y
        STA D
        LDA #0
        STA D+6
        STA D+7
        JMP QDATFET
prompts .BYTE $F7, 0, $F5, 0, $F3, 0, $F1

modify  JSR ask
memory  JSR MHEXTD
        JSR DISPLAY
        BCS command
        LDY #4
        LDA (0,X)
shift   ASL A
        DEY
        BNE shift
        ORA KEY
        STA (0,X)
        JMP memory

up      INC 0,X
        BNE moved
        INC 1,X
moved   JSR QHEXTD1
        JMP memory

down    LDA 0,X
        BNE down1
        DEC 1,X
down1   DEC 0,X
        JMP moved

go      JSR ask
        JMP (GAP)

resume  LDA REGA
        LDX REGX
        LDY REGY
        RTI

point   JSR ask
        LDA (0,X)
        BEQ remove
        STA SAVED
        LDA #0
        BEQ change
remove  LDA SAVED
change  STA (0,X)
        JSR MHEXTD
        JMP RESTART

store   JSR ask
        LDX #TAP
        STX D
        JSR QDATFET
        LDX #3          ; first the end, then the start, high bytes first
store1  LDA FAP,X
        JSR PUTBYTE
        DEX
        BPL store1
        INX
store2  LDA (FAP,X)
        JSR PUTBYTE
        JSR COM16
        BNE store2
        JMP RESTART

load    LDX #3
load1   JSR GETBYTE
        STA FAP,X
        DEX
        BPL load1
        INX
load2   JSR GETBYTE
        STA (FAP,X)
        STA PORTB       ; as a pattern on the display
        JSR COM16
        BNE load2
        JMP RESTART

; Entered by BRK, if USERIRQ leads here
broken  STA REGA
        STX REGX
        STY REGY
        PLA
        PHA
        STA KEY
        LDA #$FF
        STA REPEAT
        LDX #KEY
        JSR QUAD        ; A X Y P, until a key
        CLD
        TSX
        STX D+3
        LDA #1
        STA D+2
        SEC
        LDA STACK+2,X
        SBC RECAL
        STA STACK+2,X
        STA D+1
        LDA STACK+3,X
        SBC #0
        STA STACK+3,X
        STA D
        LDX #D+3
        JSR QUAD        ; PC SP
        JMP entry

; --- The cassette: 300 baud, a start bit, eight from the lowest, a stop bit ---
putbyte LDY #$40
        STY DDRA
        LDY #0
        STY PORTA
        JSR WAIT
        LDY #8
put1    LSR A
        PHA
        LDA #0
        BCC put2
        LDA #$40
put2    STA PORTA
        PLA
        JSR WAIT
        DEY
        BNE put1
        LDA #$40
        STA PORTA
        JMP WAIT

half    STY TEMP
        LDY #72
half1   DEY
        BNE half1
half2   DEY             ; 256 more
        BNE half2
        LDY TEMP
        RTS

getbyte LDY #8
get1    BIT PORTA
        BMI get1
        JSR HALFWAIT
get2    JSR WAIT        ; to the middle of the next bit
        PHA
        LDA PORTA
        ASL A
        PLA
        ROR A
        DEY
        BNE get2
        JMP WAIT

; --- The addresses that the manual gives ---
        *= $FE00
QUAD    JMP quad        ; shows the bytes at X-3 to X, then as DISPLAY
        *= $FE0C
DISPLAY JMP scan        ; shows the digits until a key: A = its code, carry for a command
        *= $FE5E
MHEXTD  LDA (0,X)       ; shows the byte that the address at X points to
        *= $FE60
RDHEXTD LDY #6          ; shows A on the right
        BNE DHEXTD
        *= $FE64
QHEXTD1 LDY #3          ; shows the address at X on digits 1-4
        *= $FE66
QHEXTD2 JMP pair        ; the same, up to digit Y+1
        *= $FE6F
DHEXTD  JMP two         ; shows A on digits Y and Y+1
        *= $FE7A
HEXTD   JMP one         ; shows the low half of A on digit Y
        *= $FE88
QDATFET JMP fetch       ; takes an address to X, until a command key
        *= $FEA0
COM16   INC 6,X         ; adds 1 to the address at X+6, and
        BNE NOINC
        INC 7,X
        *= $FEA6
NOINC   LDA 6,X         ; compares it with the one at X+8
        CMP 8,X
        BNE differ
        LDA 7,X
        CMP 9,X
differ  RTS
        *= $FEB1
PUTBYTE JMP putbyte     ; A to the cassette
        *= $FECD
WAIT    JSR HALFWAIT    ; the time of a bit
        *= $FED0
HALFWAIT JMP half
        *= $FEDD
GETBYTE JMP getbyte     ; the cassette to A
        *= $FEF3
RESET   JMP start
        *= $FF04
RESTART JMP nextkey     ; where programs end
        *= $FFAD
NMI     JMP (USERNMI)
        *= $FFB0
IRQ     JMP (USERIRQ)
        *= $FFB3
BREAK   JMP broken
        *= $FFEA
FONT    .BYTE $3F, $06, $5B, $4F, $66, $6D, $7D, $07, $7F, $6F, $77, $7C, $58, $5E, $79, $71
        *= $FFFA
        .WORD NMI, RESET, IRQ
        .END RESET
