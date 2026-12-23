; TEST jmp and jsr: the target register is read before the slot changes it
; EXPECT r1=13 r2=0 pr=ret
start:
        mov     #0,r1
        mov.l   p_sub,r2
        jsr     @r2
        mov     #0,r2
ret:    add     #1,r1
        mov.l   p_done,r3
        jmp     @r3
        add     #2,r1
        add     #100,r1
sub:    rts
        add     #10,r1
done:   sleep
        .align  4
p_sub:  .long   sub
p_done: .long   done
