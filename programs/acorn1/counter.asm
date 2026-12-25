; Counter
; Counts in decimal. A key starts again from 0.

DISPLAY = $FE0C          ; the monitor: shows D; with REPEAT < $80 just once
DHEXTD  = $FE6F         ; and this shows A on digits Y and Y+1
REPEAT  = $0E
D       = $10
count   = $20

        *= $0200
start   LDX #7
        LDA #0
clear   STA D,X
        STA count,X
        DEX
        BPL clear
        LDA #$1F        ; DISPLAY returns this when there is no new key
        STA REPEAT
next    LDX #2          ; three bytes, on the right
        LDY #6
show    LDA count,X
        JSR DHEXTD
        DEY
        DEY
        DEX
        BPL show
        LDX #4          ; about a tenth of a second
wait    JSR DISPLAY
        CMP #$1F
        BNE start
        DEX
        BNE wait
        SED
        SEC
        LDX #2
add     LDA count,X
        ADC #0
        STA count,X
        DEX
        BPL add
        CLD
        JMP next
        .END start
