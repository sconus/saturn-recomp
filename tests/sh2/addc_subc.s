; TEST addc and subc as 64-bit add and subtract, carry in and out
; EXPECT r1=0 r2=4 r5=0 r6=0 r8=1 r9=0xFFFFFFFF r10=3 r13=0 r14=0xFFFFFFFF t=1
start:
        clrt
        mov     #-1,r1
        mov     #1,r2
        mov     #1,r3
        mov     #2,r4
        addc    r3,r1
        addc    r4,r2
        movt    r5
        sett
        mov     #-1,r6
        mov     #0,r7
        addc    r7,r6
        movt    r8
        clrt
        mov     #0,r9
        mov     #4,r10
        mov     #1,r11
        mov     #0,r12
        subc    r11,r9
        subc    r12,r10
        movt    r13
        sett
        mov     #0,r14
        subc    r12,r14
        sleep
