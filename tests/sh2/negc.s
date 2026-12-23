; TEST negc as a 64-bit negate, borrow in and out
; EXPECT r1=0xFFFFFFFF r2=0xFFFFFFFF r3=1 r5=0 r6=0
start:
        clrt
        mov     #1,r1
        mov     #0,r2
        negc    r1,r1
        negc    r2,r2
        movt    r3
        clrt
        mov     #0,r4
        negc    r4,r5
        movt    r6
        sleep
