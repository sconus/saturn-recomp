; TEST CD audio from a program: track 2 by track number feeds the SCSP EXTS inputs; each reading of L = 7n + 2000, R = 4000 - 5n has 5L + 7R = 38000
; DISC audio=30
; EXPECT r8=0 r9=200 r13=1 r10=0x0300 r11=0x0102
        .base   0x06004000
start:  mov.l   p_hirq,r5
        mov     #0,r0
        mov.w   r0,@r5          ; HIRQ: all cleared
        ; Play track 2 index 1 to track 2 index 1 (its end)
        mov.w   c_play,r1
        mov.w   c_t2,r2
        mov     #0,r3
        bsr     cdcmd
        mov.w   c_t2,r4
        mov.l   p_exts,r5
w1:     mov.l   @r5,r0          ; EXTS L (high half), R (low half)
        tst     r0,r0
        bt      w1
        mov     r0,r12          ; the first reading
        mov     #0,r8           ; readings that break the rule
        mov     #0,r9           ; readings that keep it
        mov.w   c_200,r7
        mov.l   c_38000,r6
rd:     mov.l   @r5,r0
        mov     r0,r14
        mov     r0,r1
        shlr16  r1              ; L
        extu.w  r0,r2           ; R
        mov     r1,r3
        shll2   r3
        add     r1,r3           ; 5L
        mov     r2,r4
        shll2   r4
        shll    r4
        sub     r2,r4           ; 7R
        add     r4,r3
        extu.w  r3,r3
        cmp/eq  r6,r3
        bt      good
        bra     next
        add     #1,r8
good:   add     #1,r9
next:   mov.w   c_wait,r0
dly:    dt      r0
        bf      dly
        dt      r7
        bf      rd
        ; the waveform moved on between the first and the last reading
        mov     #0,r13
        cmp/eq  r12,r14
        bt      same
        mov     #1,r13
same:   mov     #0,r1
        mov     #0,r2
        mov     #0,r3
        bsr     cdcmd
        mov     #0,r4
        mov.w   c_ff00,r0
        and     r0,r1
        mov     r1,r10          ; PLAY
        mov     r2,r11          ; audio track 2
        mov     #-16,r0
        ldc     r0,sr
        sleep

c_play:   .word 0x1000
c_t2:     .word 0x0201
c_200:    .word 200
c_wait:   .word 300
c_ff00:   .word 0x7F00
        .align  4
c_38000:  .long 38000
p_exts:   .long 0x25B00EE0

; ---- CD block helpers (the same in every tests/cd program) ----
; cdcmd: r1-r4 to CR1-CR4, wait for CMOK, the response back in r1-r4
; (zero-extended). Uses r0, r5.
cdcmd:  mov.l   p_cr1,r5
        mov.w   r1,@r5
        add     #4,r5
        mov.w   r2,@r5
        add     #4,r5
        mov.w   r3,@r5
        add     #4,r5
        mov.w   r4,@r5
        mov.l   p_hirq,r5
cw:     mov.w   @r5,r0
        tst     #1,r0
        bt      cw
        mov.l   p_cr1,r5
        mov.w   @r5,r1
        extu.w  r1,r1
        add     #4,r5
        mov.w   @r5,r2
        extu.w  r2,r2
        add     #4,r5
        mov.w   @r5,r3
        extu.w  r3,r3
        add     #4,r5
        mov.w   @r5,r4
        rts
        extu.w  r4,r4
; waith: wait for any of the HIRQ bits in r6, then clear them. Uses r0, r5.
waith:  mov.l   p_hirq,r5
wh:     mov.w   @r5,r0
        and     r6,r0
        tst     r0,r0
        bt      wh
        mov     r6,r0
        not     r0,r0
        rts
        mov.w   r0,@r5
        .align  4
p_cr1:  .long   0x25890018
p_hirq: .long   0x25890008
