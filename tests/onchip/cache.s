; TEST cache: a cached read keeps an old copy after a write that goes around the cache; purge, CCR purge, address array, cache as RAM
; EXPECT r9=0x1111 r10=0x80B4 r11=0x1111 r12=0x2222 r13=0x2222 r14=0x3333 r6=0x3333 r7=0x4444
; EXPECT r1=0xCAFE r2=0xBEEF mem32[0x8000]=0x4444
start:
        mov.l   p_ccr,r8
        mov.l   p_x,r4          ; 0x8000 in the cached area
        mov.l   p_xt,r5         ; the same RAM through the cache-through area
        mov     #0,r0
        mov.b   r0,@r8          ; cache off
        mov.l   p_1111,r0
        mov.l   r0,@r4
        mov     #0x11,r0
        mov.b   r0,@r8          ; CE, and CP purges every line
        mov.l   @r4,r9          ; miss: the line is filled (LRU all clear: way 3)
        mov     #-63,r0         ; 0xC1: way 3 selected for the address array
        mov.b   r0,@r8
        mov.l   p_aa,r3
        mov.l   @r3,r10         ; tag 0x8000, LRU 0x0B, valid
        mov.l   p_2222,r0
        mov.l   r0,@r5          ; RAM changes behind the cache
        mov.l   @r4,r11         ; old copy from the cache
        mov.l   @r5,r12         ; new value from RAM
        mov.l   p_purge,r3
        mov.l   r0,@r3          ; associative purge of the line
        mov.l   @r4,r13         ; refilled: new value
        mov.l   p_3333,r0
        mov.l   r0,@r4          ; cached write: RAM and cache both change
        mov.l   @r5,r14
        mov.l   @r4,r6
        mov.l   p_4444,r0
        mov.l   r0,@r5          ; behind the cache again
        mov     #0x11,r0
        mov.b   r0,@r8          ; CCR purge
        mov.l   @r4,r7          ; new value
        mov     #0x09,r0        ; CE and two-way mode: ways 0-1 are RAM
        mov.b   r0,@r8
        mov.l   p_cram,r3
        mov.l   p_cafe,r0
        mov.l   r0,@r3
        mov.l   p_beef,r0
        mov.l   r0,@(4,r3)
        mov.w   @(2,r3),r0
        extu.w  r0,r1
        mov.w   @(6,r3),r0
        extu.w  r0,r2
        mov     #0,r0
        mov.b   r0,@r8
        sleep
        .align  4
p_ccr:  .long   0xFFFFFE92
p_x:    .long   0x00008000
p_xt:   .long   0x20008000
p_aa:   .long   0x60008000
p_purge: .long  0x40008000
p_cram: .long   0xC0000000
p_1111: .long   0x1111
p_2222: .long   0x2222
p_3333: .long   0x3333
p_4444: .long   0x4444
p_cafe: .long   0xCAFE
p_beef: .long   0xBEEF
