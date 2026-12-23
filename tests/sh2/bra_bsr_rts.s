; TEST bra, bsr, rts with delay slots; PR points after the slot
; EXPECT r1=9 r2=5 r3=ret pr=ret
start:
        mov     #0,r1
        bsr     sub
        mov     #5,r2
ret:    add     #1,r1
        bra     done
        add     #3,r1
        add     #100,r1
sub:    rts
        add     r2,r1
done:   sts     pr,r3
        sleep
