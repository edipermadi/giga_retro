; Ducks
; Twenty ducks fly past, one at a time. The digits are numbered 0 to 7 from the
; left: press the number of the one where the duck is. A hit makes the next
; ones faster. At the end the number of hits shows; a key starts again.

DISPLAY = $FE0C          ; the monitor: shows D; with REPEAT < $80 just once
DHEXTD  = $FE6F         ; and this shows A on digits Y and Y+1
REPEAT  = $0E
D       = $10
ducks   = $20           ; to come
hits    = $21
speed   = $22           ; scans for each digit
place   = $23
step    = $24           ; 1 or $FF
left    = $25           ; scans before it moves on
seed    = $26

        *= $0200
start   LDA #20
        STA ducks
        LDA #12
        STA speed
        LDA #0
        STA hits
        LDA #$1F        ; DISPLAY returns this when there is no new key
        STA REPEAT
launch  JSR blank
        LDX #12         ; a pause
pause   JSR DISPLAY
        INC seed
        DEX
        BNE pause
        LDX #0
        LDY #1
        LDA seed        ; from the left or the right?
        ASL A
        EOR seed
        ADC ducks
        STA seed
        AND #4
        BEQ fly
        LDX #7
        LDY #$FF
fly     STX place
        STY step
move    JSR blank
        LDX place
        LDA #$63        ; the duck
        STA D,X
        LDA speed
        STA left
wait    JSR DISPLAY
        CMP #$1F
        BEQ nokey
        CMP place
        BEQ hit
nokey   DEC left
        BNE wait
        LDA place
        CLC
        ADC step
        STA place
        CMP #8
        BCC move
        BCS nextone     ; it got away
hit     TAX
        LDA #$49        ; feathers
        STA D,X
        SED
        LDA hits
        CLC
        ADC #1
        STA hits
        CLD
        LDA speed
        CMP #4
        BCC falls
        DEC speed
falls   LDX #15
fall    JSR DISPLAY
        DEX
        BNE fall
nextone DEC ducks
        BNE launch
        JSR blank
        LDA hits
        LDY #6
        JSR DHEXTD
over    JSR DISPLAY
        CMP #$1F
        BEQ over
        JMP start

blank   LDX #7
        LDA #0
blank1  STA D,X
        DEX
        BPL blank1
        RTS
        .END start
