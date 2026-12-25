@ Teletype
@ Shows HELLO, prints a greeting and echoes what is typed on the serial port.
        .syntax unified
        .cpu    cortex-m3
        .thumb
        adr     r0, hello
        ldmia   r0, {r1, r2}
        mov     r0, #0x40000000         @ the digits
        stmia   r0!, {r1, r2}
        adr     r4, text
print:  ldrb    r0, [r4], #1
        cbz     r0, echo
        svc     3                       @ send it
        b       print
echo:   svc     4                       @ a character, or -1
        cmp     r0, #0
        blt     echo
        svc     3
        cmp     r0, #13
        bne     echo
        movs    r0, #10
        svc     3
        b       echo
        .balign 4
hello:  .byte   0x76, 0x79, 0x38, 0x38, 0x3F, 0, 0, 0
text:   .asciz  "\r\nHELLO FROM THE ARM\r\nTYPE ON YOUR PC\r\n"
