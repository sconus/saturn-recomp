; TEST SCU DMA from a program: level 0 started by GO into sound RAM with its end interrupt, level 1 back to work RAM twice with RUP, level 2 in indirect mode started by V-blank IN, and the illegal-transfer interrupt
; ENTRY h_d0
; ENTRY h_d1
; ENTRY h_d2
; ENTRY h_bad
; EXPECT r9=5 r1=0x05A00110
; EXPECT mem32[0x06000600]=0x0B0A0A09 mem32[0x06000604]=0x0C000000
; EXPECT mem32[0x05A00100]=0x11223344 mem32[0x05A0010C]=0xDDEEFF00
; EXPECT mem32[0x06000700]=0x99AABBCC mem32[0x06000704]=0xDDEEFF00
; EXPECT mem32[0x05E00000]=0x11223344 mem32[0x05E00004]=0 mem32[0x05A00200]=0xDDEEFF00
; EXPECT mem32[0x06000800]=0
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_ims,r12
        mov.w   v_ims,r0
        mov.l   r0,@r12         ; IMS: the three DMA ends and the illegal transfer
        mov     #0,r9
        mov.l   p_log,r13
        mov     #0,r0
        ldc     r0,sr
        ; level 0: 16 bytes into sound RAM
        mov.l   p_d0,r8
        mova    src,r0
        mov.l   r0,@r8          ; D0R
        mov.l   p_snd,r0
        mov.l   r0,@(4,r8)      ; D0W
        mov     #16,r0
        mov.l   r0,@(8,r8)      ; D0C
        mov.w   v_ad,r0
        mov.l   r0,@(12,r8)     ; D0AD: read add 4, write add 2
        mov     #7,r0
        mov.l   r0,@(20,r8)     ; D0MD: started by GO
        mov.w   v_go,r0
        mov.l   r0,@(16,r8)     ; D0EN: enable and GO
w1:     mov     r9,r0
        cmp/eq  #1,r0
        bf      w1
        ; level 1: 8 bytes back to work RAM, twice, the read address going on
        mov.l   p_d1,r8
        mov.l   p_snd,r0
        mov.l   r0,@r8          ; D1R
        mov.l   p_dst,r0
        mov.l   r0,@(4,r8)      ; D1W
        mov     #8,r0
        mov.l   r0,@(8,r8)      ; D1C
        mov.w   v_ad,r0
        add     #1,r0
        mov.l   r0,@(12,r8)     ; D1AD: write add 4, for work RAM (plans/20)
        mov.l   v_rup,r0
        mov.l   r0,@(20,r8)     ; D1MD: RUP, started by GO
        mov.w   v_go,r0
        mov.l   r0,@(16,r8)
w2:     mov     r9,r0
        cmp/eq  #2,r0
        bf      w2
        mov.w   v_go,r0
        mov.l   r0,@(16,r8)     ; again: the next 8 bytes over the first
w3:     mov     r9,r0
        cmp/eq  #3,r0
        bf      w3
        mov.l   @r8,r1          ; D1R after the two
        ; level 2: a table of two transfers at V-blank IN
        mov.l   p_d2,r8
        mova    table,r0
        mov.l   r0,@(4,r8)      ; D2W: the table
        mov.w   v_ad,r0
        mov.l   r0,@(12,r8)
        mov.l   v_ind,r0
        mov.l   r0,@(20,r8)     ; D2MD: indirect, V-blank IN
        mov     #1,r2
        shll8   r2
        mov.l   r2,@(16,r8)     ; D2EN: enable only
w4:     mov     r9,r0
        cmp/eq  #4,r0
        bf      w4
        ; level 0 from work RAM to work RAM: illegal, nothing moves
        mov.l   p_d0,r8
        mova    src,r0
        mov.l   r0,@r8
        mov.l   p_bad,r0
        mov.l   r0,@(4,r8)
        mov.w   v_go,r0
        mov.l   r0,@(16,r8)
w5:     mov     r9,r0
        cmp/eq  #5,r0
        bf      w5
        mov.w   v_none,r0
        mov.l   r0,@r12         ; IMS: all masked, so the program can end
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_d0:   mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov     #11,r0
        bra     log
        mov.w   v_c11,r1
h_d1:   mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov     #10,r0
        bra     log
        mov.w   v_c10,r1
h_d2:   mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov     #9,r0
        bra     log
        mov.w   v_c9,r1
h_bad:  mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov     #12,r0
        mov.w   v_c12,r1
log:    mov.b   r0,@r13         ; the source's bit number
        add     #1,r13
        add     #1,r9
        mov.l   r1,@(4,r12)     ; IST: clear that bit
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop
v_ims:  .word   0xA1FF
v_none: .word   0xBFFF
v_ad:   .word   0x0101
v_go:   .word   0x0101
v_c9:   .word   0xFDFF          ; IST values clearing one bit
v_c10:  .word   0xFBFF
v_c11:  .word   0xF7FF
v_c12:  .word   0xEFFF
        .align  4
p_icr:  .long   0xFFFFFEE0
p_ims:  .long   0x25FE00A0
p_log:  .long   0x26000600
p_d0:   .long   0x25FE0000
p_d1:   .long   0x25FE0020
p_d2:   .long   0x25FE0040
p_snd:  .long   0x25A00100
p_dst:  .long   0x26000700
p_bad:  .long   0x26000800
v_rup:  .long   0x00010007
v_ind:  .long   0x01000000
src:    .long   0x11223344
        .long   0x55667788
        .long   0x99AABBCC
        .long   0xDDEEFF00
table:  .long   4
        .long   0x25E00000
        .long   src
        .long   4
        .long   0x25A00200
        .long   src+12+0x80000000
vectors:
        .space  0x49*4
        .long   h_d2
        .long   h_d1
        .long   h_d0
        .long   h_bad
