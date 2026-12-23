; TEST swap.b, swap.w, xtrct, movt, sett, clrt
; EXPECT r2=0x12347856 r3=0x56781234 r4=0x5678AABB r5=1 r6=0 t=0
start:
        mov.l   v1,r1
        swap.b  r1,r2
        swap.w  r1,r3
        mov.l   v2,r4
        xtrct   r1,r4
        sett
        movt    r5
        clrt
        movt    r6
        sleep
        .align  4
v1:     .long   0x12345678
v2:     .long   0xAABBCCDD
