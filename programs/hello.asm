; Scrolling message
; Drives the display's I/O ports directly, without the monitor.

POS     = $E0           ; first character shown
SCANS   = $E1           ; scans left at this position

        *= $0200
start   CLD
        LDA #$7F
        STA PADD        ; segments are outputs
        LDA #$3F
        STA PBDD        ; so is the digit select
        LDA #0
        STA POS
scroll  LDA #50
        STA SCANS
scan    LDY POS
        LDX #$09        ; the leftmost digit
digit   LDA #0
        STA SAD         ; dark while changing digits
        STX SBD
        LDA msg,Y
        STA SAD
        LDA #100        ; about 0.7 ms
wait    SEC
        SBC #1
        BNE wait
        INY
        INX
        INX
        CPX #$15
        BNE digit
        DEC SCANS
        BNE scan
        INC POS
        LDA POS
        CMP #20
        BNE scroll
        LDA #0
        STA POS
        BEQ scroll

msg     .BYTE 0,0,0,0,0,0
        .BYTE $76,$79,$38,$38,$3F,0     ; HELLO
        .BYTE $3D,$06,$3D,$77,0         ; GIGA
        .BYTE $50,$06,0                 ; r1
        .BYTE 0,0,0,0,0,0
        .END start
