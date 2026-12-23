; TEST a byte push and pop through A7 moves it by 2
; EXPECT d1=$12 sp=$FFF00 mem8[$FFEFE]=$12 pc=done
        .base   $1000
start:  move.b  #$12,-(sp)
        move.b  (sp)+,d1
done:   bra.s   done
