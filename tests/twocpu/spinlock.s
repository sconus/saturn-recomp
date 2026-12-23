; TEST two CPUs: a TAS.B spinlock guards a shared counter; 100 increments each give 200
; SLAVE slave
; EXPECT r9=200 mem32[0x5104]=200 mem8[0x5100]=0 s.r6=0 r6=0
start:
        bsr     work
        nop
        mov.l   p_done,r1
wait:   mov.l   @r1,r0
        tst     r0,r0
        bt      wait
        mov.l   p_count,r7
        mov.l   @r7,r9
        sleep
slave:  bsr     work
        nop
        mov.l   p_done,r1
        mov     #1,r0
        mov.l   r0,@r1
        sleep
work:   mov.l   p_lock,r8
        mov.l   p_count,r7
        mov     #100,r6
again:  tas.b   @r8
        bf      again           ; T=1: the lock was free and is now ours
        mov.l   @r7,r0
        add     #1,r0
        mov.l   r0,@r7
        mov     #0,r0
        mov.b   r0,@r8          ; release
        dt      r6
        bf      again
        rts
        nop
        .align  4
p_lock: .long   0x20005100
p_count: .long  0x20005104
p_done: .long   0x20005108
