; TEST cmp/eq (both forms), cmp/hs, cmp/ge, cmp/hi, cmp/gt, cmp/pz, cmp/pl, cmp/str
; EXPECT r1=1 r4=0 r5=1 r6=0 r7=0 r8=1 r9=0 r10=1 r11=1 r12=0 r0=1 r13=0
start:
        mov     #-5,r0
        cmp/eq  #-5,r0
        movt    r1
        mov     #3,r2
        mov     #-3,r3
        cmp/eq  r2,r3
        movt    r4
        cmp/hs  r2,r3
        movt    r5
        cmp/ge  r2,r3
        movt    r6
        cmp/hi  r3,r2
        movt    r7
        cmp/gt  r3,r2
        movt    r8
        cmp/pz  r3
        movt    r9
        cmp/pl  r2
        movt    r10
        mov     #0,r11
        cmp/pz  r11
        movt    r11
        mov     #0,r12
        cmp/pl  r12
        movt    r12
        mov.l   s1,r13
        mov.l   s2,r14
        cmp/str r13,r14
        movt    r0
        mov.l   s3,r14
        cmp/str r13,r14
        movt    r13
        sleep
        .align  4
s1:     .long   0x41424344
s2:     .long   0x31324335
s3:     .long   0x31323334
