; Counter
; Counts tenths of a second in decimal. A key starts again from 0.

        ORG 0900H
start   LD HL,0
        LD (count),HL
        LD (count+1),HL
next    LD HL,count+2   ; the highest two digits first
        LD DE,digits
        LD B,3
show    LD A,(HL)
        RRCA
        RRCA
        RRCA
        RRCA
        CALL convert
        LD A,(HL)
        CALL convert
        DEC HL
        DJNZ show
        LD B,32
wait    PUSH BC
        LD HL,digits
        CALL scan
        POP BC
        CALL key
        JR C,start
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

convert PUSH HL         ; the low half of A to the digit at DE
        AND 0FH
        LD HL,font
        ADD A,L
        LD L,A
        LD A,(HL)
        LD (DE),A
        INC DE
        POP HL
        RET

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
font    DB 0EBH,28H,0CDH,0ADH,2EH,0A7H,0E7H,29H,0EFH,0AFH
count   DS 3
digits  DS 6
