; TEST compares with equal operands: hs and ge true, hi and gt false
; EXPECT r3=1 r4=1 r5=0 r6=0 r7=1
start:
        mov     #-7,r2
        cmp/hs  r2,r2
        movt    r3
        cmp/ge  r2,r2
        movt    r4
        cmp/hi  r2,r2
        movt    r5
        cmp/gt  r2,r2
        movt    r6
        cmp/eq  r2,r2
        movt    r7
        sleep
