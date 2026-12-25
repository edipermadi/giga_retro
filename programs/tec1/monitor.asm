; The TEC-1 emulator's own monitor. It was written for this project, but takes
; the RST calls and the program address from the TEC-1's later monitors, so
; that programs for those run on it.
;
;   RST 00H  reset
;   RST 08H  waits until no key is down, then for a key: A and I = its code
;   RST 10H  waits for a new key only
;   RST 18H  shows the display buffer once, then as RST 20H
;   RST 20H  a new key: Z and C set, A and I = its code; still held: C set;
;            none: neither, and A = FFH
;   RST 38H  ends the program and shows the address after it. So does RET,
;            with the address where it started.
;   Those below, from 0040H. They keep the registers that they don't mention.

display EQU 0800H       ; six digits, from the left
current EQU 0806H       ; the address on the display
mode    EQU 0808H       ; 0 = digits change the data, 1 = the address
fresh   EQU 0809H       ; 0 = the next digit starts a new number
held    EQU 080AH       ; not 0 = the key was seen already
again   EQU 080BH       ; scans until a held key repeats
systop  EQU 0850H       ; the monitor's stack
usertop EQU 0900H       ; the program's stack, and above it the program
ramlast EQU 0FFFH

        ORG 0000H
        JP reset
        ORG 0008H
release RST 20H
        JR C,release
        NOP             ; and on to RST 10H
        NOP
        NOP
        NOP
        NOP
        ORG 0010H
press   RST 20H
        JR NZ,press
        RET
        ORG 0018H
        CALL scan
        NOP
        NOP
        NOP
        NOP
        NOP
        ORG 0020H
        JP readkey
        ORG 0028H
        RET
        ORG 0030H
        RET
        ORG 0038H
        JP stopped
        ORG 0040H
        JP tone         ; 0040H: C = pitch, HL = half waves
        JP puthex       ; 0043H: A as two digits at DE, which moves on; changes A
        JP scan         ; 0046H: shows the display buffer once
        JP beep         ; 0049H

        ORG 0066H       ; the keyboard's interrupt
        PUSH AF
        IN A,(0)
        AND 1FH
        LD I,A
        POP AF
        RETN

font    DB 0EBH,28H,0CDH,0ADH,2EH,0A7H,0E7H,29H
        DB 0EFH,0AFH,6FH,0E6H,0C3H,0ECH,0C7H,47H

readkey PUSH BC
        LD B,20H        ; the encoder may take a moment
look    IN A,(3)
        BIT 6,A
        JR Z,down
        DJNZ look
        POP BC
        XOR A
        LD (held),A
        DEC A
        RET
down    DJNZ down       ; takes about as long as finding none
        POP BC
        LD A,(held)
        OR A
        SCF
        RET NZ
        DEC A
        LD (held),A
        IN A,(0)
        AND 1FH
        LD I,A
        CP A
        SCF
        RET

scan    PUSH AF
        PUSH BC
        PUSH HL
        LD HL,display
        LD C,20H        ; the leftmost digit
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
        POP HL
        POP BC
        POP AF
        RET

beep    PUSH BC
        PUSH HL
        LD C,40H
        LD HL,60
        CALL tone
        POP HL
        POP BC
        RET

tone    PUSH AF
        PUSH BC
        PUSH HL
        XOR A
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
        POP HL
        POP BC
        POP AF
        RET

puthex  PUSH AF
        RRCA
        RRCA
        RRCA
        RRCA
        CALL onehex
        POP AF
onehex  PUSH HL
        AND 0FH
        LD HL,font
        ADD A,L
        LD L,A
        LD A,(HL)
        LD (DE),A
        INC DE
        POP HL
        RET

; --- The monitor itself ---

reset   LD SP,systop
        IM 1
        XOR A
        LD (mode),A
        LD (held),A
        LD HL,usertop
        LD (current),HL
        LD C,50H
        LD HL,60
        CALL tone
        LD C,28H
        LD HL,120
        CALL tone
        JP main

stopped POP HL
        LD (current),HL
ended   LD SP,systop    ; a program's RET comes here
        XOR A
        OUT (1),A
        LD (mode),A
main    XOR A
        LD (fresh),A
update  CALL show
wait    RST 18H
        JR Z,newkey
        JR NC,wait
        LD HL,again     ; + and - repeat
        DEC (HL)
        JR NZ,wait
        LD (HL),36
        IN A,(0)
        BIT 5,A
        JR Z,wait
        AND 1FH
        CP 10H
        JR Z,plus
        CP 11H
        JR Z,minus
        JR wait

newkey  CALL beep
        LD E,A
        LD A,150
        LD (again),A
        LD A,(mode)
        LD D,A
        LD HL,(current)
        LD A,E
        CP 10H
        JR NC,command
        LD A,(fresh)
        BIT 0,D
        JR NZ,address
        OR A
        JR NZ,adddata
        LD (HL),A
adddata LD A,E
        RLD
        JR entered
address OR A
        JR NZ,addaddr
        LD HL,0
addaddr ADD HL,HL
        ADD HL,HL
        ADD HL,HL
        ADD HL,HL
        LD A,L
        OR E
        LD L,A
        LD (current),HL
entered LD A,1
        LD (fresh),A
        JR update

command LD A,D          ; while it takes an address, they only end that
        OR A
        JR NZ,setmode
        LD A,E
        CP 13H
        JR Z,setmode1
        CP 12H
        JR Z,go
        IN A,(0)
        BIT 5,A         ; low with SHIFT
        LD A,E
        JR Z,edit
        CP 10H
        JR Z,plus
minus   LD HL,(current)
        DEC HL
        JR moved
plus    LD HL,(current)
        INC HL
moved   LD (current),HL
        JP main

setmode1 LD D,0
setmode LD A,D
        XOR 1
        LD (mode),A
        JP main

go      LD SP,usertop
        LD DE,ended
        PUSH DE
        JP (HL)

; SHIFT + makes room for a byte at the address, SHIFT - removes it.
edit    LD A,H
        SUB 9           ; only in the program's memory
        CP 7
        JP NC,main
        EX DE,HL
        LD HL,ramlast
        OR A
        SBC HL,DE
        LD B,H          ; the bytes after this one
        LD C,L
        LD H,D
        LD L,E
        LD A,B
        OR C
        JR Z,blank
        IN A,(0)
        AND 1FH
        CP 10H
        JR Z,insert
        INC HL
        LDIR
        EX DE,HL
        JR blank
insert  LD HL,ramlast-1
        LD DE,ramlast
        LDDR
        LD HL,(current)
blank   LD (HL),0
        JP main

show    LD DE,display
        LD HL,(current)
        LD A,H
        CALL puthex
        LD A,L
        CALL puthex
        LD A,(HL)
        CALL puthex
        LD HL,display+4
        LD B,2
        LD A,(mode)
        OR A
        JR Z,points
        LD HL,display
        LD B,4
points  SET 4,(HL)
        INC HL
        DJNZ points
        RET
