; TEST changed code: a patched routine and one copied to RAM run in the interpreter (run-time hash), with identical results
; DISC
; RECOMP changed=1 fallback=8
; EXPECT r8=1 r9=2 r10=0x77 r11=3
        .base   0x06004000
start:  bsr     patch_me
        nop
        mov     r0,r8           ; 1
        mova    patch_me,r0
        mov     r0,r1
        mov.w   new_insn,r0     ; "mov #2,r0"
        mov.w   r0,@r1          ; patch the first instruction
        bsr     patch_me
        nop
        mov     r0,r9           ; 2, from the changed code
        ; copy "copied" (data in the image) to 0x06080000 and run it
        mova    copied,r0
        mov     r0,r1
        mov.l   p_dest,r2
        mov     #4,r3
cp:     mov.l   @r1+,r0
        mov.l   r0,@r2
        dt      r3
        bf/s    cp
        add     #4,r2
        mov.l   p_dest,r0
        jsr     @r0
        nop
        mov     r0,r10          ; 0x77
        bsr     patch_me        ; the patched routine once more
        mov     #0,r0
        add     #1,r0
        mov     r0,r11          ; 3
        mov     #-16,r0
        ldc     r0,sr
        sleep

patch_me:
        mov     #1,r0
        rts
        nop

        .align  4
copied: .word   0xE077          ; mov #0x77,r0
        .word   0x000B          ; rts
        .word   0x0009          ; nop
        .word   0x0009
        .long   0
        .long   0
new_insn: .word 0xE002          ; mov #2,r0
        .align  4
p_dest: .long   0x06080000
