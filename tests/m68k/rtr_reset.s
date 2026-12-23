; TEST rtr restores CCR and PC; reset and nop; clocks
; EXPECT sr=$271F sp=$FFF00 cycles=228 pc=done
        .base   $1000
start:  pea     ret1                    ; 20
        move.w  #$001F,-(sp)            ; 12
        rtr                             ; 20
        moveq   #1,d0
ret1:   reset                           ; 132
        nop                             ;  4
done:   bra.s   done
