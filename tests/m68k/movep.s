; TEST movep word and long, both directions; clocks
; EXPECT mem32[$2000]=$11002200 mem32[$2004]=$33004400 mem32[$2008]=$00330044 d1=$11223344 d2=$3344 cycles=144 pc=done
        .base   $1000
start:  lea     $2000,a0                ; 12
        move.l  #$11223344,d0           ; 12
        movep.l d0,(0,a0)               ; 24
        movep.w d0,(9,a0)               ; 16
        movep.l (0,a0),d1               ; 24
        movep.w (9,a0),d2               ; 16
done:   bra.s   done
