; TEST bcc short and word, taken and not, bra, bsr/rts, dbcc, scc to Dn; clocks
; EXPECT d1=0 d2=$FFFF d3=3 d4=0 d5=$FF sp=$FFF00 cycles=190 pc=done
        .base   $1000
start:  moveq   #0,d0                   ;  4
        beq.s   t1                      ; 10 taken
        moveq   #1,d1
t1:     bne.s   t2                      ;  8 not taken
        bne     t2                      ; 12 not taken
        bra     t2                      ; 10
        moveq   #2,d1
t2:     bsr     sub                     ; 18, rts 16
        moveq   #2,d2                   ;  4
loop:   addq.w  #1,d3                   ;  4
        dbf     d2,loop                 ; 10 10 14
        moveq   #0,d4                   ;  4
        dbeq    d4,loop                 ; 12: condition true
        seq     d5                      ;  6: true
done:   bra.s   done
sub:    rts
