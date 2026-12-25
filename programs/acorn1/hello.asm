; Hello
; A running text. A key ends it.

DISPLAY = $FE0C         ; the monitor: shows D; with REPEAT < $80 just once
RESET   = $FEF3
REPEAT  = $0E
D       = $10
at      = $20

        *= $0200
start   LDA #$1F        ; DISPLAY returns this when there is no new key
        STA REPEAT
        LDA #0
        STA at
step    LDX #0
        LDY at
copy    LDA words,Y
        STA D,X
        INY
        INX
        CPX #8
        BNE copy
        LDX #10
wait    JSR DISPLAY
        CMP #$1F
        BNE done
        DEX
        BNE wait
        INC at
        LDA at
        CMP #last-words-8
        BCC step
        BCS start
done    JMP RESET

words   .BYTE 0, 0, 0, 0, 0, 0, 0, 0
        .BYTE $76, $79, $38, $38, $3F, 0             ; HELLO
        .BYTE $77, $39, $3F, $50, $54, 0             ; ACORN
        .BYTE $06, $6F, $07, $6F                     ; 1979
        .BYTE 0, 0, 0, 0, 0, 0, 0, 0
last    .END start
