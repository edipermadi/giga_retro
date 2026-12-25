@ Runs the cases of test_cortexm3.cpp on QEMU's Cortex-M3 (board mps2-an385), and
@ writes the results to a file. Everything after a case is SVC, so whatever it
@ does ends in the handler below, which saves the state and starts the next one.
    .syntax unified
    .cpu cortex-m3
    .thumb
    .equ FIELD, 0x21000000      @ 8 MB of SVC, with the case in the middle
    .equ CODE,  0x21400000
    .equ CASES, 0x21800000      @ the count, then 20 words each: R0-R12, SP, LR, APSR, code
    .equ RESULTS, 0x21C00000    @ 20 words each: R0-R12, SP, LR, PC, xPSR, exception, memory's sum
    .equ DATA,  0x20010000
    .equ WORDS, 2048
    .equ VARS,  0x20008000      @ the next case, how many are left, the next result

    .word 0x20008000, start + 1
    .rept 14
    .word handler + 1
    .endr

    .thumb_func
start:
    ldr r0, =FIELD
    ldr r1, =0xDF00DF00
    ldr r2, =0x21800000
1:  str r1, [r0], #4
    cmp r0, r2
    bne 1b
    ldr r0, =CASES
    ldr r1, [r0], #4
    ldr r2, =RESULTS
    ldr r3, =VARS
    stmia r3, {r0-r2}
    bl fill
    svc 0                       @ to be in the handler, with nothing to save

    .thumb_func
fill:                           @ word i of the data is i * 0x9E3779B1
    ldr r0, =DATA
    ldr r1, =WORDS
    ldr r2, =0x9E3779B1
    movs r3, #0
1:  str r3, [r0], #4
    add r3, r2
    subs r1, #1
    bne 1b
    bx lr

    .thumb_func
handler:                        @ uses no stack: SP is the case's
    ldr r0, =VARS
    ldr r1, [r0, #12]           @ 0 the first time
    cmp r1, #0
    beq next
    ldr r1, [r0, #8]
    add r1, #8
    stmia r1!, {r2-r12}         @ R0 and R1 follow from the frame
    sub r1, #52
    mov r2, sp
    ldmia r2, {r4-r11}          @ R0-R3, R12, LR, PC, xPSR
    stmia r1, {r4-r7}
    str r8, [r1, #48]
    add r2, #32
    tst r11, #0x200
    it ne
    addne r2, #4
    str r2, [r1, #52]
    str r9, [r1, #56]
    str r10, [r1, #60]
    str r11, [r1, #64]
    mrs r3, ipsr
    str r3, [r1, #68]
    ldr r3, =DATA + 64          @ a wild SP is a difference by itself
    subs r4, r2, r3
    cmp r4, #WORDS * 4 - 64
    it hi
    movhi r2, r3
    sub r2, #40                 @ hide the exception's frame
    movs r3, #0
    movs r4, #10
1:  str r3, [r2], #4
    subs r4, #1
    bne 1b
    ldr r2, =DATA
    ldr r4, =WORDS
2:  ldr r5, [r2], #4
    add r3, r5, r3, ror #1
    subs r4, #1
    bne 2b
    str r3, [r1, #72]
    add r1, #80
    str r1, [r0, #8]
    bl fill
    ldr r0, =CODE
    ldr r1, =0xDF00DF00
    str r1, [r0]
    str r1, [r0, #4]
    str r1, [r0, #8]
    ldr r0, =VARS
next:
    movs r1, #1
    str r1, [r0, #12]
    ldr r1, [r0, #4]
    cbz r1, done
    subs r1, #1
    str r1, [r0, #4]
    ldr r1, [r0]
    add r2, r1, #80
    str r2, [r0]
    ldr r0, =CODE
    ldr r2, [r1, #64]
    str r2, [r0]
    ldr r2, [r1, #68]
    str r2, [r0, #4]
    ldr r2, [r1, #72]
    str r2, [r0, #8]
    dsb
    isb
    ldr r2, [r1, #52]
    sub r2, #32
    mov sp, r2
    ldmia r1, {r3-r6}
    stmia r2!, {r3-r6}
    ldr r3, [r1, #48]
    ldr r4, [r1, #56]
    mov r5, r0
    ldr r6, [r1, #60]
    orr r6, #0x01000000
    stmia r2!, {r3-r6}
    add r1, #16
    ldmia r1, {r4-r11}
    clrex
    mvn lr, #6                  @ back to thread mode, on the main stack
    bx lr

done:                           @ semihosting: open, write, exit
    ldr r0, =0x20007000
    mov sp, r0
    movs r0, #1
    ldr r1, =openArguments
    bkpt 0xAB
    ldr r1, =VARS + 16
    str r0, [r1]
    ldr r2, =RESULTS
    str r2, [r1, #4]
    ldr r3, =VARS
    ldr r3, [r3, #8]
    subs r3, r2
    str r3, [r1, #8]
    movs r0, #5
    bkpt 0xAB
    movs r0, #0x18
    ldr r1, =0x20026
    bkpt 0xAB
    b .
    .ltorg
    .balign 4
openArguments:
    .word name, 5, 11           @ "wb"
name:
    .asciz "results.bin"
