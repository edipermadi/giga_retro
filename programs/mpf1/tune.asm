; Tune
; Plays the Ode to Joy, by Beethoven. Listen at the audio jack.

TONE    EQU 05E4H       ; HL periods of 2*(44+13*C) cycles

C5      EQU 128         ; the pitches for TONE
D5      EQU 114
E5      EQU 101
F5      EQU 95
G5      EQU 84

        ORG 1800H
        LD IX,notes
play    LD C,(IX+0)
        LD L,(IX+1)
        LD H,(IX+2)
        LD A,H
        OR L
        JR Z,done
        CALL TONE
        LD BC,3000      ; a short pause
pause   DEC BC
        LD A,B
        OR C
        JR NZ,pause
        INC IX
        INC IX
        INC IX
        JR play
done    RST 30H         ; back to the monitor

notes   DB E5
        DW 200
        DB E5
        DW 200
        DB F5
        DW 212
        DB G5
        DW 238
        DB G5
        DW 238
        DB F5
        DW 212
        DB E5
        DW 200
        DB D5
        DW 178
        DB C5
        DW 159
        DB C5
        DW 159
        DB D5
        DW 178
        DB E5
        DW 200
        DB E5
        DW 300
        DB D5
        DW 89
        DB D5
        DW 356
        DB E5
        DW 200
        DB E5
        DW 200
        DB F5
        DW 212
        DB G5
        DW 238
        DB G5
        DW 238
        DB F5
        DW 212
        DB E5
        DW 200
        DB D5
        DW 178
        DB C5
        DW 159
        DB C5
        DW 159
        DB D5
        DW 178
        DB E5
        DW 200
        DB D5
        DW 267
        DB C5
        DW 79
        DB C5
        DW 318
        DB 0
        DW 0
