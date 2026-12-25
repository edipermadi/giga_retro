@ Dice
@ Any key rolls two dice, and any key stops them.
        .syntax unified
        .cpu    cortex-m3
        .thumb
        .equ    PORTS, 0x40000000       @ the digits; the keys are 8 further
        mov     r4, #PORTS
        movs    r5, #0                  @ the dice, 0 to 5
        movs    r6, #0
        adr     r7, faces
        str     r5, [r4]                @ clear the display
        str     r5, [r4, #4]
        svc     2                       @ wait for a key
roll:   adds    r5, #1
        cmp     r5, #6
        ittt    eq                      @ the next three only if equal
        moveq   r5, #0
        addeq   r6, #1
        cmpeq   r6, #6
        it      eq
        moveq   r6, #0
        ldrb    r0, [r7, r5]
        strb    r0, [r4, #2]
        ldrb    r0, [r7, r6]
        strb    r0, [r4, #5]
        ldr     r0, [r4, #8]            @ a key?
        adds    r0, #1
        beq     roll
        svc     2                       @ it stops them; the next one rolls again
        b       roll
        .balign 4
faces:  .byte   0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D
