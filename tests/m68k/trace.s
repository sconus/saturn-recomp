; TEST trace: every instruction started with T set is followed by a trace exception
; VECTOR 9 tr
; EXPECT d0=3 d1=5 sr=$2704 pc=done
        .base   $1000
start:  move    #$A700,sr               ; not traced (T was clear)
        nop                             ; traced
        moveq   #5,d1                   ; traced
        andi    #$7FFF,sr               ; traced (T was set when it started)
        moveq   #0,d6
done:   bra.s   done
tr:     addq.l  #1,d0
        rte
