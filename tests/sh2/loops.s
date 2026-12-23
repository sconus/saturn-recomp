; TEST a backward bf loop with dt, plus nop
; EXPECT r1=15 r2=0 cycles=29
start:
        mov     #0,r1
        mov     #5,r2
loop:   add     r2,r1
        dt      r2
        bf      loop
        nop
        sleep
