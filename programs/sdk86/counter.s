; Counter
; Counts in decimal in the data field. INTR stops it, and GO continues.
        .equ    KBDATA, 0xFFE8          ; 8279
        .equ    KBCMD, 0xFFEA

        mov     dx, KBCMD
        mov     al, 0xD0                ; clear the display
        out     dx, al
        xor     bx, bx                  ; the count
show:   mov     dx, KBCMD
        mov     al, 0x90                ; write digits from the right
        out     dx, al
        mov     dx, KBDATA
        mov     di, bx
        mov     cx, 4
digit:  mov     si, di
        and     si, 15
        mov     al, cs:segs[si]
        out     dx, al
        shr     di, 1
        shr     di, 1
        shr     di, 1
        shr     di, 1
        loop    digit
        mov     cx, 7000
wait:   loop    wait
        mov     al, bl                  ; add 1, in decimal
        add     al, 1
        daa
        mov     bl, al
        mov     al, bh
        adc     al, 0
        daa
        mov     bh, al
        jmp     show
segs:   .byte   0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
