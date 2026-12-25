; Hello
; A running text.

        ORG 0900H
start   LD DE,text
step    LD B,50
hold    PUSH BC
        LD H,D
        LD L,E
        CALL scan
        POP BC
        DJNZ hold
        INC DE
        LD HL,5         ; the end comes in on the right
        ADD HL,DE
        LD A,(HL)
        CP 0FFH
        JR NZ,step
        JR start

; Shows the six digits at HL for 3 ms
scan    LD C,20H        ; the leftmost digit
digit   LD A,(HL)
        OUT (2),A
        LD A,C
        OUT (1),A
        LD B,40H
lit     DJNZ lit
        XOR A
        OUT (1),A
        INC HL
        SRL C
        JR NZ,digit
        RET

text    DB 0,0,0,0,0,0
        DB 6EH,0C7H,0C2H,0C2H,0EBH,0            ; HELLO
        DB 46H,0C7H,0C3H,4,28H,0                ; TEC-1
        DB 0E3H,28H,0E3H,6FH                    ; GIGA
        DB 0,0,0,0,0,0,0FFH
