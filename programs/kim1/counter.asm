; Counter
; Counts up in decimal, lighting the display with the monitor's SCANDS.

DELAY   = $E0           ; how many scans to show each count

        *= $0200
start   CLD
        LDA #0
        STA INH         ; SCANDS shows POINTH POINTL INH
        STA POINTL
        STA POINTH
next    LDA #$10
        STA DELAY
show    JSR SCANDS      ; light the display once
        DEC DELAY
        BNE show
        SED             ; add 1, in decimal
        CLC
        LDA INH
        ADC #1
        STA INH
        LDA POINTL
        ADC #0
        STA POINTL
        LDA POINTH
        ADC #0
        STA POINTH
        CLD
        JMP next
        .END start
