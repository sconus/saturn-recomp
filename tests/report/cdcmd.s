; TEST black-screen report: the CD block refuses a command it does not know (0x0F; MPEG card commands, refused when there is no card, are not counted: games ask them to find the card)
; DISC
; REPORT the CD block refused 1 command(s): the first was 0x0F, the last 0x0F
        .base   0x06004000
start:  mov.l   p_hirq,r5
        mov     #0,r0
        mov.w   r0,@r5          ; HIRQ: all cleared
        mov.l   p_cr1,r5
        mov.w   c_cmd,r0
        mov.w   r0,@r5
        mov     #0,r0
        mov.w   r0,@(4,r5)
        mov.w   r0,@(8,r5)
        mov.w   r0,@(12,r5)     ; CR4 written: the command goes
        mov.l   p_hirq,r5
cw:     mov.w   @r5,r0
        tst     #1,r0           ; CMOK
        bt      cw
here:   bra     here
        nop
c_cmd:  .word   0x0F00
        .align  4
p_cr1:  .long   0x25890018
p_hirq: .long   0x25890008
