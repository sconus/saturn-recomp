; TEST the SH-2 polls sound RAM while the 68000 runs: each read first brings the 68000 up to that moment, so the poll counts are fixed (values from the first run, checked against the clocks: reset 40 + move 16 before the flag; step 18: a sound RAM read costs 48 cycles and the copy's writes wait for the B-bus buffer, so there are fewer, slower polls; since step 18's instruction fetches the code runs outside the cache, as after a reset, at 7 cycles a fetch: 2 polls each, about twice the cycles)
; SATURN
; M68K pollram.s68 0x06020000
; EXPECT r10=2 r11=1 r12=2 cycles=0x7684
; EXPECT mem16[0x05A01000]=0x5A5A mem16[0x05A01004]=0x1234 mem16[0x05A01006]=0x1234
        .base   0x06004000
start:
        ; copy the 68000 program into sound RAM, a word at a time
        mov.l   p_prog,r1
        mov.l   p_snd,r2
        mov.w   v_len,r3
copy:   mov.w   @r1+,r0
        mov.w   r0,@r2
        add     #2,r2
        dt      r3
        bf      copy
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov     #6,r4
        bsr     cmd             ; SNDON
        nop
        mov.l   p_flag,r1
        mov.w   v_flag,r2
        mov     #0,r10
poll:   add     #1,r10          ; polls until the 68000's first write
        mov.w   @r1,r0
        cmp/eq  r2,r0
        bf      poll
        mov.w   @(2,r1),r0
        mov     r0,r11          ; the 68000's count when the SH-2 looks
        mov.w   v_tok,r0
        mov.w   r0,@(4,r1)      ; the token
        mov     r0,r3
        mov     #0,r12
echo:   add     #1,r12          ; polls until the echo
        mov.w   @(6,r1),r0
        cmp/eq  r3,r0
        bf      echo
        mov     #-16,r0
        ldc     r0,sr
        sleep

; run SMPC command r4 and wait until it is done
cmd:    mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      cmd
        mov     #1,r0
        mov.b   r0,@(0x63,gbr)
        mov     r4,r0
        mov.b   r0,@(0x1F,gbr)
c1:     mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      c1
        rts
        nop

v_len:  .word   0x0300          ; words
v_flag: .word   0x5A5A
v_tok:  .word   0x1234
        .align  4
p_prog: .long   0x06020000
p_snd:  .long   0x25A00000
p_flag: .long   0x25A01000
p_smpc: .long   0x20100000
