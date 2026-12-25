; Invaders
; Numbers march in from the right, faster and faster. Press a number to shoot
; it. If one gets out on the left, the score shows; a key starts again.

        ORG 0900H
start   LD HL,field
        LD B,6
        XOR A
clear   LD (HL),A
        INC HL
        DJNZ clear
        LD (score),A
        LD A,160
        LD (speed),A

march   LD A,(field)
        OR A
        JR NZ,over
        LD HL,field+1
        LD DE,field
        LD BC,5
        LDIR
        LD HL,seed
        LD A,R
        ADD A,(HL)
        LD (HL),A
        RLCA
        RLCA
        RLCA
        XOR (HL)
        AND 0FH
        INC A
        CP 11
        JR C,enter
        XOR A           ; a gap
enter   LD (field+5),A
        LD A,(speed)
        LD B,A
frame   PUSH BC
        CALL draw
        CALL key
        CALL C,shoot
        POP BC
        DJNZ frame
        JR march

shoot   CP 10
        RET NC
        INC A
        LD HL,field     ; the one in front
        LD B,6
aim     CP (HL)
        JR Z,hit
        INC HL
        DJNZ aim
        RET
hit     LD (HL),0
        LD A,(score)
        ADD A,1
        DAA
        LD (score),A
        LD A,(speed)
        CP 40
        JR C,fast
        SUB 3
        LD (speed),A
fast    LD C,30H
        LD HL,50
        JP tone

over    LD HL,field
        LD B,4
wipe    LD (HL),0
        INC HL
        DJNZ wipe
        LD A,(score)
        LD C,A
        RRCA
        RRCA
        RRCA
        RRCA
        AND 0FH
        INC A
        LD (HL),A
        INC HL
        LD A,C
        AND 0FH
        INC A
        LD (HL),A
        LD C,0F0H
        LD HL,200
        CALL tone
ended   CALL draw
        CALL key
        JR NC,ended
        JP start

; Shows the field: 0 is a gap, 1-10 are the digits
draw    LD HL,field
        LD DE,digits
        LD B,6
convert LD A,(HL)
        PUSH HL
        LD HL,font
        ADD A,L
        LD L,A
        LD A,(HL)
        LD (DE),A
        POP HL
        INC HL
        INC DE
        DJNZ convert
        LD HL,digits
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

; Carry = a new key, and A = its code
key     IN A,(3)
        BIT 6,A         ; low while a key is down
        JR Z,down
        XOR A
        LD (was),A
        RET
down    LD A,(was)
        OR A
        RET NZ
        INC A
        LD (was),A
        IN A,(0)
        AND 1FH
        SCF
        RET
was     DB 1            ; GO is still down
font    DB 0
        DB 0EBH,28H,0CDH,0ADH,2EH,0A7H,0E7H,29H,0EFH,0AFH
field   DS 6
digits  DS 6
score   DS 1
speed   DS 1
seed    DS 1
