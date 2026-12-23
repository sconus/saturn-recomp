; TEST rotl, rotr, rotcl, rotcr
; EXPECT r2=3 r3=1 r4=0xC0000000 r5=1 r6=2 r7=1 r8=0x40000000 r9=1 r10=1 r11=0 r12=0x80000000 r13=0
start:
        mov.l   v,r1
        mov     r1,r2
        rotl    r2
        movt    r3
        mov     r1,r4
        rotr    r4
        movt    r5
        clrt
        mov     r1,r6
        rotcl   r6
        movt    r7
        clrt
        mov     r1,r8
        rotcr   r8
        movt    r9
        sett
        mov     #0,r10
        rotcl   r10
        movt    r11
        sett
        mov     #0,r12
        rotcr   r12
        movt    r13
        sleep
        .align  4
v:      .long   0x80000001
