; Dice
; Hold any key to roll. The last two digits are the dice.

        *= $0200
start   CLD
        LDA #$D1        ; spells "d1CE"
        STA POINTH
        LDA #$CE
        STA POINTL
        LDA #$11
        STA INH
show    JSR SCANDS      ; returns 0 if no key is down
        BEQ show
        INC INH         ; next throw: 11..16, 21..26, up to 66
        LDA INH
        AND #$0F
        CMP #7
        BNE show
        LDA INH
        CLC
        ADC #$0A
        STA INH
        CMP #$71
        BNE show
        LDA #$11
        STA INH
        BNE show
        .END start
