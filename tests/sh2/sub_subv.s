; TEST sub, subv overflow
; EXPECT r1=7 r3=0x7FFFFFFF r5=1 r6=4 r7=0 r8=0x80000000 t=1
start:
        mov     #10,r1
        mov     #3,r2
        sub     r2,r1
        mov.l   min,r3
        mov     #1,r4
        subv    r4,r3
        movt    r5
        mov     #5,r6
        subv    r4,r6
        movt    r7
        mov.l   max,r8
        mov     #-1,r9
        subv    r9,r8
        sleep
        .align  4
max:    .long   0x7FFFFFFF
min:    .long   0x80000000
