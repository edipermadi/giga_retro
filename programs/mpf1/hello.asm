; Hello
; Moves a text through the display. Any key stops it, until the key is up.

SCAN1   EQU 0624H       ; shows the six digits at IX for 10 ms; no carry = a key is down

        ORG 1800H
start   LD IX,end-6     ; the first six characters; the display starts at its right end
        LD C,end-text-6
next    LD B,25
show    PUSH BC
        CALL SCAN1
        POP BC
        JR NC,show
        DJNZ show
        DEC IX
        DEC C
        JP P,next
        JR start

; Backwards. The segments e g f a b c, the point, and d are bits 0-7.
text    DB 0,0,0,0,0,0
        DB 30H,02H,0FH,1FH,0A1H ; uPF-1
        DB 0
        DB 0BDH,85H,85H,8FH,37H ; HELLO
        DB 0,0,0,0,0,0
end
