; Dice
; Any key rolls the dice at both ends of the display. They slow down and stop.

SCAN    EQU 05FEH       ; shows the six digits at IX until a key is pressed
SCAN1   EQU 0624H       ; the same for 10 ms
HEX7    EQU 0689H       ; A as a digit
TONE    EQU 05E4H       ; HL periods of 2*(44+13*C) cycles

        ORG 1800H
        LD IX,digits
        CALL throw
wait    CALL SCAN
        LD D,1          ; how long to show each throw
roll    PUSH DE
        CALL throw
        LD C,60
        LD HL,4
        CALL TONE       ; a click
        POP DE
        LD B,D
show    PUSH BC
        PUSH DE
        CALL SCAN1
        POP DE
        POP BC
        DJNZ show
        INC D
        LD A,D
        CP 14
        JR NZ,roll
        JR wait

throw   LD HL,digits    ; both dice, from the refresh counter
        CALL one
        LD HL,digits+5
one     LD A,(seed)
        LD B,A
        LD A,R
        ADD A,B
        RLCA
        LD (seed),A
        AND 7FH
six     SUB 6           ; the remainder, 1 to 6
        JR NC,six
        ADD A,7
        PUSH HL
        CALL HEX7
        POP HL
        LD (HL),A
        RET
seed    DB 5
digits  DB 0,0,0,0,0,0
