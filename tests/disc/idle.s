; TEST waiting loops (plans/14): a loop that keeps a count in RAM while it polls the FRT overflow flag is never skipped, and a loop that only polls the flag ends exactly when the flag comes up, recompiled as interpreted
; DISC
; EXPECT r9=2 r10=2 r11=0
        .base   0x06004000
start:  mov.l   p_ftcsr,r1
        mov.b   @r1,r0
        mov     #0,r0
        mov.b   r0,@r1          ; clear the FRT flags
        mov.l   p_count,r2
        mov     #0,r0
        mov.l   r0,@r2
loop1:  mov.l   @r2,r3          ; a count in RAM: the registers are the same every pass
        add     #1,r3
        mov.l   r3,@r2
        mov     #0,r3
        mov.b   @r1,r0
        tst     #2,r0           ; OVF
        bt      loop1
        and     #2,r0
        mov     r0,r9
        mov     #0,r0
        mov.b   r0,@r1          ; clear OVF
loop2:  mov.b   @r1,r0          ; only reads the flag
        tst     #2,r0
        bt      loop2
        and     #2,r0
        mov     r0,r10
        mov.l   @r2,r8          ; how many passes the first loop made
        mov     #0,r11
        mov     #-16,r0
        ldc     r0,sr
        sleep
        .align  4
p_ftcsr: .long  0xFFFFFE11
p_count: .long  0x06030000
