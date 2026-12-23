; TEST adda, suba, addq/subq to An, movea.w: whole register, sign extended, flags kept; clocks
; EXPECT a0=$FFFF8000 a1=$FF0 a2=1 a3=$FFFFFFFE a4=$FFFFFFFE sr=$2718 cycles=124 pc=done
        .base   $1000
start:  move    #$1F,ccr                ; 16
        move.w  #$8000,d0               ;  8 (move: N=1, V=C=0)
        adda.w  d0,a0                   ;  8
        lea     $1000,a1                ; 12
        suba.l  #$10,a1                 ; 16
        addq.w  #1,a2                   ;  8
        subq.l  #2,a3                   ;  8
        movea.w #$FFFE,a4               ;  8
done:   bra.s   done
