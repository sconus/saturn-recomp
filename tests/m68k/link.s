; TEST link and unlk; clocks
; EXPECT a6=$5000 sp=$FFF00 mem32[$FFEFC]=$5000 mem32[$FFEF8]=$11 cycles=104 pc=done
        .base   $1000
start:  lea     $5000,a6                ; 12
        link    a6,#-8                  ; 16
        move.l  #$11,(-4,a6)            ; 24
        unlk    a6                      ; 12
done:   bra.s   done
