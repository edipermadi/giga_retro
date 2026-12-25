; Dice
; Any key rolls two dice, and any key stops them.
        .equ    KBDATA, 0xFFE8          ; 8279
        .equ    KBCMD, 0xFFEA

        mov     dx, KBCMD
        mov     al, 0xD3                ; clear the display and the keys
        out     dx, al
        xor     bx, bx                  ; the dice, 0 to 5
        call    key
roll:   inc     bl
        cmp     bl, 6
        jb      show
        mov     bl, 0
        inc     bh
        cmp     bh, 6
        jb      show
        mov     bh, 0
show:   mov     dx, KBCMD
        mov     al, 0x94                ; the address field
        out     dx, al
        mov     dx, KBDATA
        mov     al, bl
        call    face
        mov     al, 0
        out     dx, al
        mov     al, bh
        call    face
        mov     dx, KBCMD
        in      al, dx
        and     al, 15                  ; any keys?
        jz      roll
        call    key                     ; this one stops them
        call    key                     ; and the next one rolls again
        jmp     roll

face:   push    bx                      ; show AL + 1
        lea     bx, segs
        xlatb   cs:[bx]
        out     dx, al
        pop     bx
        ret

key:    mov     dx, KBCMD               ; wait for a key and take it
        in      al, dx
        and     al, 15
        jz      key
        mov     al, 0x40
        out     dx, al
        mov     dx, KBDATA
        in      al, dx
        ret
segs:   .byte   0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D
