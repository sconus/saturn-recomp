; TEST front end sound check (not a disc test: it never ends). The SH-2 writes a square wave of 4
; samples (12000, 12000, -12000, -12000) into sound RAM and plays it on slot 0, looped, at one
; sample a step with SDIR (no envelope), DISDL 7 and DIPAN 0x02 (left side 6 dB lower). Run by
; satview --headless --wav in scripts/check.sh; its output is compared with tests/frontend/ref/beep.wav.
; DISC
        .base   0x06004000
start:  mov.l   p_snd,r1
        mov.w   v_hi,r0
        mov.w   r0,@r1
        mov.w   r0,@(2,r1)
        mov.w   r0,@(8,r1)
        mov.w   v_lo,r0
        mov.w   r0,@(4,r1)
        mov.w   r0,@(6,r1)
        ; the SCSP registers from the table: offset, value; -1 ends
        mov.l   p_scsp,r1
        mova    regs,r0
        mov     r0,r2
set:    mov.w   @r2+,r3
        cmp/pz  r3
        bf      loop
        mov.w   @r2+,r0
        add     r1,r3
        bra     set
        mov.w   r0,@r3
loop:   bra     loop
        nop

v_hi:   .word   12000
v_lo:   .word   -12000
        .align  4
regs:   .word   0x0400, 0x000F  ; MVOL 15
        .word   0x0002, 0x1000  ; slot 0: SA 0x1000
        .word   0x0004, 0x0000  ; LSA 0
        .word   0x0006, 0x0004  ; LEA 4
        .word   0x000C, 0x0100  ; SDIR
        .word   0x0016, 0xE200  ; DISDL 7, DIPAN 0x02
        .word   0x0000, 0x1820  ; KYONEX, KYONB, normal loop
        .word   -1
        .align  4
p_snd:  .long   0x25A01000
p_scsp: .long   0x25B00000
