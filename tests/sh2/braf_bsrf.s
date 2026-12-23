; TEST braf and bsrf (target = address of branch + 4 + Rm)
; EXPECT r1=15 pr=b2
start:
        mov     #0,r1
        mov     #t1-b1,r2
        braf    r2
        add     #1,r1
b1:     add     #50,r1
t1:     mov     #sub-b2,r3
        bsrf    r3
        add     #2,r1
b2:     add     #4,r1
        sleep
sub:    rts
        add     #8,r1
