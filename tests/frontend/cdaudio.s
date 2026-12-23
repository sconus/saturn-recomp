; TEST front end CD audio check (not a disc test: it never ends). The SH-2 sets the SCSP's master
; volume to 15 and sends EXTS L (slot 16) to the left only and EXTS R (slot 17) to the right only,
; at EFSDL 7, then plays audio track 2 (L = 7n + 2000, R = 4000 - 5n, mkdisc's test waveform).
; Run by satview --headless --wav in scripts/check.sh; its output is compared with
; tests/frontend/ref/cdaudio.wav and with the first samples worked out by hand.
; DISC audio=60
        .base   0x06004000
start:  mov.l   p_scsp,r1
        mov.w   v_mvol,r0
        mov.w   v_off,r2
        add     r1,r2
        mov.w   r0,@r2          ; MVOL 15
        mov.w   v_s16,r2
        add     r1,r2
        mov.w   v_l,r0
        mov.w   r0,@r2          ; slot 16: EFSDL 7, EFPAN 0x1F (left)
        mov.w   v_s17,r2
        add     r1,r2
        mov.w   v_r,r0
        mov.w   r0,@r2          ; slot 17: EFSDL 7, EFPAN 0x0F (right)
        ; Play: track 2 index 1 to track 2 index 1
        mov.l   p_cr1,r5
        mov.w   v_play,r0
        mov.w   r0,@r5
        mov.w   v_t2,r0
        mov.w   r0,@(4,r5)
        mov     #0,r0
        mov.w   r0,@(8,r5)
        mov.w   v_t2,r0
        mov.w   r0,@(12,r5)
loop:   bra     loop
        nop

v_mvol: .word   0x000F
v_off:  .word   0x0400
v_s16:  .word   0x0216
v_s17:  .word   0x0236
v_l:    .word   0x00FF
v_r:    .word   0x00EF
v_play: .word   0x1000
v_t2:   .word   0x0201
        .align  4
p_scsp: .long   0x25B00000
p_cr1:  .long   0x25890018
