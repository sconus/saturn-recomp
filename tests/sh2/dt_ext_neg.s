; TEST dt, exts.b/w, extu.b/w, neg, not
; EXPECT r1=0 r2=0 r3=1 r5=0xFFFFFF80 r6=0xFFFFF680 r7=0x80 r8=0xF680 r9=0x80 r10=0xEDCB097F
start:
        mov     #3,r1
        dt      r1
        movt    r2
        dt      r1
        dt      r1
        movt    r3
        mov.l   v,r4
        exts.b  r4,r5
        exts.w  r4,r6
        extu.b  r4,r7
        extu.w  r4,r8
        neg     r5,r9
        not     r4,r10
        sleep
        .align  4
v:      .long   0x1234F680
