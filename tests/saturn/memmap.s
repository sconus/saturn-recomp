; TEST Saturn memory map from the CPU: work RAM mirrors, backup RAM odd bytes, 16-bit VDP2 registers and colour RAM, BIOS and cartridge areas, SCU registers, 27-bit wrap
; SATURN
; EXPECT r1=0x12345678 r2=0xCAFEF00D r3=0xFFFFFF5A r4=0x1234 r5=0xFFFFCCDD r6=0x42 r7=0
; EXPECT r8=0xFFFFFFFF r9=4 r10=0 r11=0 r12=0xFFFFBEEF r13=0x11223344 r14=0x0BADC0DE
; EXPECT mem8[0x00180001]=0x5A mem8[0x00180000]=0xFF mem8[0x00190001]=0x5A mem16[0x05F80010]=0x1234
; EXPECT mem32[0x06000200]=0xCAFEF00D mem32[0x00200100]=0x12345678 mem32[0x06000100]=0x0BADC0DE
        .base   0x06004000
start:
        ; low work RAM, read back through its mirror
        mov.l   v1,r0
        mov.l   a_lw,r1
        mov.l   r0,@r1
        mov.l   a_lw_m,r1
        mov.l   @r1,r1
        ; high work RAM: write through a mirror, read the real address
        mov.l   v2,r0
        mov.l   a_hw_m,r2
        mov.l   r0,@r2
        mov.l   a_hw,r2
        mov.l   @r2,r2
        ; backup RAM: odd byte kept, even byte ignored, word read
        mov.l   a_bk,r3
        mov     #0x5A,r0
        mov.b   r0,@(1,r3)
        mov     #0x77,r0
        mov.b   r0,@r3
        mov.w   @r3,r3
        ; VDP2 register: word write kept, byte write ignored, read through a mirror
        mov.l   a_v2r,r4
        mov.w   v4,r0
        mov.w   r0,@r4
        mov     #0x99,r0
        mov.b   r0,@(1,r4)
        mov.l   a_v2r_m,r4
        mov.w   @r4,r4
        extu.w  r4,r4
        ; colour RAM: long write, word read through a mirror
        mov.l   v5,r0
        mov.l   a_cram,r5
        mov.l   r0,@r5
        mov.l   a_cram_m,r5
        mov.w   @r5,r5
        ; VDP2 VRAM: byte write, long read through the mirror
        mov.l   a_vram,r6
        mov     #0x42,r0
        mov.b   r0,@(3,r6)
        mov.l   a_vram_m,r6
        mov.l   @r6,r6
        ; BIOS area ignores writes
        mov.l   a_bios,r7
        mov.l   v1,r0
        mov.l   r0,@r7
        mov.l   @r7,r7
        ; no cartridge: all ones
        mov.l   a_cart,r8
        mov.l   @r8,r8
        ; SCU: version register, a word write to the low half of IMS
        mov.l   a_scu,r10
        mov.l   @(0x28,r10),r9  ; 0x25FE00C8
        mov     #0,r0
        mov.w   r0,@(2,r10)     ; 0x25FE00A2
        mov.l   @r10,r10        ; IMS
        ; nothing mapped here
        mov.l   a_none,r11
        mov.l   @r11,r11
        ; sound RAM through its mirror
        mov.l   a_snd,r12
        mov.w   v12,r0
        mov.w   r0,@r12
        mov.l   a_snd_m,r12
        mov.w   @r12,r12
        ; VDP1 framebuffer through its mirror
        mov.l   a_fb,r13
        mov.l   v13,r0
        mov.l   r0,@r13
        mov.l   a_fb_m,r13
        mov.l   @r13,r13
        ; 27 address lines: 0x2E000100 is high work RAM 0x06000100
        mov.l   a_wrap,r14
        mov.l   v14,r0
        mov.l   r0,@r14
        mov.l   a_hw100,r14
        mov.l   @r14,r14
        mov     #-16,r0
        ldc     r0,sr
        sleep
v4:     .word   0x1234
v12:    .word   0xBEEF
        .align  4
v1:     .long   0x12345678
v2:     .long   0xCAFEF00D
v5:     .long   0xAABBCCDD
v13:    .long   0x11223344
v14:    .long   0x0BADC0DE
a_lw:   .long   0x20200100
a_lw_m: .long   0x20300100
a_hw:   .long   0x26000200
a_hw_m: .long   0x26100200
a_bk:   .long   0x20180000
a_v2r:  .long   0x25F80010
a_v2r_m: .long  0x25F80210
a_cram: .long   0x25F00000
a_cram_m: .long 0x25F01002
a_vram: .long   0x25E00000
a_vram_m: .long 0x25E80000
a_bios: .long   0x20000100
a_cart: .long   0x24FFFFFC
a_scu:  .long   0x25FE00A0
a_none: .long   0x20400000
a_snd:  .long   0x25A7FFFE
a_snd_m: .long  0x25AFFFFE
a_fb:   .long   0x25C80000
a_fb_m: .long   0x25CC0000
a_wrap: .long   0x2E000100
a_hw100: .long  0x26000100
