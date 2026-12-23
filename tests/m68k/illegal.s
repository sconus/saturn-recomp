; TEST illegal, line A and line F: stacked PC is the instruction's own address
; VECTOR 4 bad
; VECTOR 10 bad
; VECTOR 11 bad
; EXPECT mem32[$3000]=i1 mem32[$3004]=i2 mem32[$3008]=i3 exceptions=3 sp=$FFF00 pc=done
        .base   $1000
start:  lea     $3000,a5
i1:     illegal
i2:     .word   $A123
i3:     .word   $F456
done:   bra.s   done
bad:    move.l  (2,sp),(a5)+
        addq.l  #2,(2,sp)
        rte
