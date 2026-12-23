; TEST SCU DMA level 0 waiting for the sound request (factor 5): the 68000 fills sound RAM and raises the request, the DMA copies it to work RAM and its end interrupt reaches the SH-2
; SATURN
; M68K scudma.s68 0x06020000
; ENTRY h_d0
; EXPECT r9=1 mem32[0x06000700]=0x11223344 mem32[0x06000704]=0x55667788
; EXPECT mem32[0x06000708]=0x99AABBCC mem32[0x0600070C]=0xDDEEFF00 mem32[0x06000710]=0
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_prog,r1
        mov.l   p_snd,r2
        mov.w   v_len,r3
copy:   mov.w   @r1+,r0
        mov.w   r0,@r2
        add     #2,r2
        dt      r3
        bf      copy
        ; level 0: 16 bytes from sound RAM to work RAM on the sound request
        mov.l   p_d0,r8
        mov.l   p_src,r0
        mov.l   r0,@r8          ; D0R
        mov.l   p_dst,r0
        mov.l   r0,@(4,r8)      ; D0W
        mov     #16,r0
        mov.l   r0,@(8,r8)      ; D0C
        mov.w   v_ad,r0
        mov.l   r0,@(12,r8)     ; D0AD
        mov     #5,r0
        mov.l   r0,@(20,r8)     ; D0MD: factor 5, the sound request
        mov.w   v_en,r0
        mov.l   r0,@(16,r8)     ; D0EN: enable only
        mov.l   p_ims,r12
        mov.w   v_ims,r0
        mov.l   r0,@r12         ; IMS: level 0 DMA end only
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov     #6,r4
        bsr     cmd             ; SNDON
        nop
wait:   mov     r9,r0
        cmp/eq  #1,r0
        bf      wait
        mov.w   v_none,r0
        mov.l   r0,@r12
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_d0:   mov.l   r0,@-r15
        mov.w   v_c11,r0
        mov.l   r0,@(4,r12)     ; IST: clear bit 11
        add     #1,r9
        mov.l   @r15+,r0
        rte
        nop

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

v_len:  .word   0x0300
v_ad:   .word   0x0102
v_en:   .word   0x0100
v_ims:  .word   0xB7FF
v_none: .word   0xBFFF
v_c11:  .word   0xF7FF
        .align  4
p_icr:  .long   0xFFFFFEE0
p_ims:  .long   0x25FE00A0
p_d0:   .long   0x25FE0000
p_src:  .long   0x25A03000
p_dst:  .long   0x26000700
p_prog: .long   0x06020000
p_snd:  .long   0x25A00000
p_smpc: .long   0x20100000
vectors:
        .space  0x4B*4
        .long   h_d0
