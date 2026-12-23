; TEST two CPUs: the slave's cache keeps an old copy after the master changes RAM; a purge of the line brings the new value
; SLAVE slave
; EXPECT s.r1=1 s.r2=1 s.r3=2 mem32[0x5300]=2
start:
        mov.l   p_x_thru,r1
        mov     #1,r0
        mov.l   r0,@r1          ; X = 1
        mov.l   p_flag,r8
        mov     #1,r0
        mov.l   r0,@r8          ; stage 1: X is ready
mw:     mov.l   @r8,r0
        cmp/eq  #2,r0           ; stage 2: the slave has X in its cache
        bf      mw
        mov     #2,r0
        mov.l   r0,@r1          ; X = 2, through the cache-through area
        mov     #3,r0
        mov.l   r0,@r8          ; stage 3
        sleep
slave:  mov.l   p_ccr,r9
        mov     #0x11,r0
        mov.b   r0,@r9          ; cache on, purged
        mov.l   p_flag,r8
sw1:    mov.l   @r8,r0
        cmp/eq  #1,r0
        bf      sw1
        mov.l   p_x,r4
        mov.l   @r4,r1          ; cached read: 1
        mov     #2,r0
        mov.l   r0,@r8
sw3:    mov.l   @r8,r0
        cmp/eq  #3,r0
        bf      sw3
        mov.l   @r4,r2          ; still 1 from the cache
        mov.l   p_purge,r5
        mov.l   r0,@r5          ; purge the line
        mov.l   @r4,r3          ; 2
        mov     #0,r0
        mov.b   r0,@r9
        sleep
        .align  4
p_ccr:  .long   0xFFFFFE92
p_x:    .long   0x00005300
p_x_thru: .long 0x20005300
p_purge: .long  0x40005300
p_flag: .long   0x20005304
