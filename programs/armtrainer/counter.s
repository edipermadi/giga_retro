@ Counter
@ Counts up ten times a second, in decimal. The first program to try.
        .syntax unified
        .cpu    cortex-m3
        .thumb
        movs    r4, #0                  @ the count
loop:   mov     r5, r4
        movs    r0, #0                  @ its decimal digits
        movs    r6, #0                  @ where the next one goes
        movs    r7, #10
digit:  udiv    r1, r5, r7
        mls     r2, r1, r7, r5          @ the remainder
        lsls    r2, r6
        orrs    r0, r2
        adds    r6, #4
        movs    r5, r1
        bne     digit
        svc     1                       @ show R0
        movs    r0, #100
        svc     5                       @ wait 100 ms
        adds    r4, #1
        b       loop
