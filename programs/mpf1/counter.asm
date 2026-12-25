; Counter
; Counts tenths of a second in decimal. A key starts again from 0.

SCAN1   EQU 0624H       ; shows the six digits at IX for 10 ms; no carry = a key is down
HEX7SG  EQU 0678H       ; A as two digits at HL

        ORG 1800H
start   LD HL,0
        LD (count),HL
        LD (count+1),HL
        LD IX,digits
next    LD HL,count     ; the lowest two digits first
        LD DE,digits
        LD B,3
show    PUSH HL
        LD A,(HL)
        EX DE,HL
        CALL HEX7SG
        EX DE,HL
        POP HL
        INC HL
        DJNZ show
        LD B,10
wait    CALL SCAN1
        JR NC,start
        DJNZ wait
        LD HL,count
        LD B,3
        SCF
add     LD A,(HL)
        ADC A,0
        DAA
        LD (HL),A
        INC HL
        DJNZ add
        JR next
count   DS 3
digits  DS 6
