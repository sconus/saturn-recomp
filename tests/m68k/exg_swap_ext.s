; TEST exg (three forms), swap, ext.w, ext.l
; EXPECT d0=$22221111 d1=$3333 a0=0 a1=$12345678 d2=$FFFFFF80 sr=$2708 pc=done
        .base   $1000
start:  move.l  #$12345678,d0
        move.l  #$11112222,d1
        lea     $3333,a0
        exg     d0,d1
        exg     d1,a0
        exg     a0,a1
        swap    d0
        move.w  #$0080,d2
        ext.w   d2
        ext.l   d2
done:   bra.s   done
