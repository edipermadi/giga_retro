; Teletype
; Shows HELLO, prints a greeting and echoes what is typed on the serial port.
        .equ    KBDATA, 0xFFE8          ; 8279
        .equ    KBCMD, 0xFFEA
        .equ    TTDATA, 0xFFF0          ; 8251A
        .equ    TTCMD, 0xFFF2

        push    cs
        pop     ds
        cld
        mov     dx, KBCMD
        mov     al, 0x90                ; write all digits from the right
        out     dx, al
        mov     dx, KBDATA
        lea     si, hello
        mov     cx, 8
show:   lodsb
        out     dx, al
        loop    show
        lea     si, text
print:  lodsb
        or      al, al
        jz      echo
        call    putc
        jmp     print
echo:   mov     dx, TTCMD
        in      al, dx
        test    al, 2                   ; a character?
        jz      echo
        mov     dx, TTDATA
        in      al, dx
        call    putc
        cmp     al, 13
        jne     echo
        mov     al, 10
        call    putc
        jmp     echo
putc:   push    ax
        mov     dx, TTCMD
busy:   in      al, dx
        test    al, 1                   ; ready to send?
        jz      busy
        pop     ax
        mov     dx, TTDATA
        out     dx, al
        ret
hello:  .byte   0, 0, 0, 0x3F, 0x38, 0x38, 0x79, 0x76 ; OLLEH
text:   .ascii  "\r\nHELLO FROM THE SDK-86\r\nTYPE ON YOUR PC\r\n\0"
