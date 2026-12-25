; Teletype
; Prints a greeting, then echoes what is typed on the serial port.

XSAVE   = $E0

        *= $0200
start   LDX #0
next    LDA msg,X
        BEQ echo
        STX XSAVE
        JSR OUTCH
        LDX XSAVE
        INX
        BNE next
echo    JSR GETCH       ; echoes by itself
        CMP #$0D
        BNE echo
        JSR CRLF
        JMP echo

msg     .BYTE $0D,$0A,"HELLO FROM THE KIM-1",$0D,$0A
        .BYTE "TYPE ON YOUR PC",$0D,$0A,0
        .END start
