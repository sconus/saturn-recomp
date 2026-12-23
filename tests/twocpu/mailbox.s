; TEST two CPUs: a one-slot mailbox in cache-through RAM; the master sends 1..10, the slave answers with the square
; SLAVE slave
; EXPECT r9=385 s.r9=10 mem32[0x5008]=385 r15=0xF0000 s.r15=0xE0000
start:
        mov.l   p_box,r8        ; +0 full flag, +4 value, +8 total, +12 answer
        mov     #0,r9
        mov     #1,r1
send:   mov.l   r1,@(4,r8)
        mov     #1,r0
        mov.l   r0,@r8          ; full
wait:   mov.l   @r8,r0
        tst     r0,r0
        bf      wait            ; the slave empties it after answering
        mov.l   @(12,r8),r0
        add     r0,r9
        add     #1,r1
        mov     #11,r0
        cmp/eq  r0,r1
        bf      send
        mov.l   r9,@(8,r8)
        sleep
slave:  mov.l   p_box,r8
        mov     #0,r9
take:   mov.l   @r8,r0
        tst     r0,r0
        bt      take            ; wait until full
        mov.l   @(4,r8),r1
        mul.l   r1,r1
        sts     macl,r2
        mov.l   r2,@(12,r8)     ; answer first,
        mov     #0,r0
        mov.l   r0,@r8          ; then empty the slot
        add     #1,r9
        mov     #10,r0
        cmp/eq  r0,r9
        bf      take
        sleep
        .align  4
p_box:  .long   0x20005000
