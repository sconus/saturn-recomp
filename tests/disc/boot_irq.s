; TEST the BIOS starts the program with the CPU's interrupts allowed (SR 0): one that never sets SR gets its SCU DMA end interrupt
; DISC
; EXPECT r9=0 r10=1 mem32[0x06000700]=1 mem32[0x25E0103C]=0x5A5A1234
        .base   0x06004000
start:  stc     sr,r9           ; as the BIOS left it
        mov.l   p_setuint,r0    ; SYS_SETUINT(0x4B, dmaend)
        mov.l   @r0,r0
        mov.l   p_dmaend,r5
        jsr     @r0
        mov     #0x4B,r4
        mov.l   p_chgscuim,r0   ; SYS_CHGSCUIM(~0x800, 0): unmask the level 0 DMA end
        mov.l   @r0,r0
        mov.l   k_and,r4
        jsr     @r0
        mov     #0,r5
        mov.l   p_last,r1       ; the last longword to copy
        mov.l   k_data,r0
        mov.l   r0,@r1
        mov.l   p_dma,r8        ; level 0: 64 bytes to VDP2 VRAM, at once
        mov.l   p_src,r0
        mov.l   r0,@(0,r8)
        mov.l   p_dst,r0
        mov.l   r0,@(4,r8)
        mov     #64,r0
        mov.l   r0,@(8,r8)
        mov.l   k_101,r0
        mov.l   r0,@(0x0C,r8)
        mov     #7,r1
        mov.l   r1,@(0x14,r8)
        mov.l   r0,@(0x10,r8)
        mov.l   p_box,r8
        mov.l   k_limit,r2      ; wait for the handler, not for ever
wait:   mov.l   @r8,r10
        tst     r10,r10
        bf      done
        dt      r2
        bf      wait
done:   mov     #-16,r0
        ldc     r0,sr
        sleep

dmaend: mov.l   p_box,r1
        mov.l   @r1,r0
        add     #1,r0
        rts
        mov.l   r0,@r1

        .align  4
p_box:      .long 0x06000700
p_setuint:  .long 0x06000300
p_chgscuim: .long 0x06000344
p_dmaend:   .long dmaend
p_dma:      .long 0x25FE0000
p_src:      .long 0x06080000
p_last:     .long 0x2608003C
p_dst:      .long 0x25E01000
k_and:      .long 0xFFFFF7FF
k_data:     .long 0x5A5A1234
k_101:      .long 0x00000101
k_limit:    .long 20000
