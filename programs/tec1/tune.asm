; Tune
; Plays "Twinkle, Twinkle, Little Star" until RESET.

        ORG 0900H
start   LD DE,notes
play    LD A,(DE)
        INC DE
        CP 0FFH
        JR Z,rest
        PUSH DE
        LD D,A          ; bit 7 = twice as long
        AND 7FH
        LD C,A
        ADD A,A
        ADD A,C
        LD C,A
        LD B,0
        LD HL,pitches
        ADD HL,BC
        LD C,(HL)
        INC HL
        LD A,(HL)
        INC HL
        LD H,(HL)
        LD L,A
        BIT 7,D
        JR Z,short
        ADD HL,HL
short   CALL tone
        LD BC,3000      ; a gap between the notes
pause   DEC BC
        LD A,B
        OR C
        JR NZ,pause
        POP DE
        JR play
rest    LD B,8
long    LD HL,0
wait    DEC HL
        LD A,H
        OR L
        JR NZ,wait
        DJNZ long
        JR start

; C = pitch, HL = half waves
tone    XOR A
wave    OUT (1),A
        LD B,C
half    DJNZ half
        XOR 80H
        LD B,A
        DEC HL
        LD A,H
        OR L
        LD A,B
        JR NZ,wave
        XOR A
        OUT (1),A
        RET

; pitch, and the half waves in 0.35 s
pitches DB 128
        DW 366
        DB 113
        DW 411
        DB 100
        DW 461
        DB 95
        DW 489
        DB 84
        DW 549
        DB 74
        DW 616
; 0-5 = C D E F G A
notes   DB 0,0,4,4,5,5,84H
        DB 3,3,2,2,1,1,80H
        DB 4,4,3,3,2,2,81H
        DB 4,4,3,3,2,2,81H
        DB 0,0,4,4,5,5,84H
        DB 3,3,2,2,1,1,80H
        DB 0FFH
