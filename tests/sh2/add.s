; TEST add, add #imm (sign extended), addv overflow
; EXPECT r1=0xB0 r3=0x80000000 r5=1 r6=2 r7=0 r8=0x7FFFFFFF t=1
start:
        mov     #100,r1
        mov     #-50,r2
        add     r2,r1
        add     #-1,r1
        add     #127,r1
        mov.l   max,r3
        mov     #1,r4
        addv    r4,r3
        movt    r5
        mov     #1,r6
        addv    r4,r6
        movt    r7
        mov.l   min,r8
        mov     #-1,r9
        addv    r9,r8
        sleep
        .align  4
max:    .long   0x7FFFFFFF
min:    .long   0x80000000
