@ Tune
@ Plays Ode to Joy on the speaker and shows the notes.
        .syntax unified
        .cpu    cortex-m3
        .thumb
        .equ    PORTS, 0x40000000
        .equ    SPEAKER, 0x10
        .equ    TIME, 0x14              @ in microseconds
        mov     r7, #PORTS
again:  adr     r4, tune
next:   ldrb    r5, [r4], #1            @ a note, and its length in eighths
        cbz     r5, done
        ldrb    r6, [r4], #1
        mov     r0, r5
        svc     1                       @ show it
        adr     r0, periods
        subs    r0, #2                  @ the notes count from 1
        ldrh    r5, [r0, r5, lsl #1]    @ half its period
        ldr     r1, [r7, #TIME]
        movw    r0, #60000
        mla     r6, r6, r0, r1          @ when it ends
        movs    r2, #0
wave:   add     r1, r5                  @ when the next half starts
wait:   ldr     r0, [r7, #TIME]
        subs    r3, r0, r1
        bmi     wait
        eor     r2, r2, #1
        str     r2, [r7, #SPEAKER]
        subs    r3, r0, r6
        bmi     wave
        movs    r0, #25                 @ a gap between the notes
        svc     5
        b       next
done:   mov     r0, #1000
        svc     5
        b       again
        .balign 4
periods:                                @ C5 to G5, in microseconds
        .hword  956, 851, 758, 716, 638
tune:   .byte   3,4, 3,4, 4,4, 5,4, 5,4, 4,4, 3,4, 2,4
        .byte   1,4, 1,4, 2,4, 3,4, 3,6, 2,2, 2,8
        .byte   3,4, 3,4, 4,4, 5,4, 5,4, 4,4, 3,4, 2,4
        .byte   1,4, 1,4, 2,4, 3,4, 2,6, 1,2, 1,8, 0
