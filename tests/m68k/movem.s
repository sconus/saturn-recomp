; TEST movem: load and store, word loads sign extend, -(An) order and An stored first value; clocks
; EXPECT d0=$11111111 d1=$22222222 d2=$33333333 a1=$4444 d3=$FFFF8000 a2=1 a3=$3004
; EXPECT mem32[$3004]=$11111111 mem32[$3008]=$22222222 mem32[$300C]=$3010
; EXPECT d4=$11111111 d5=$22222222 d6=$3010 a4=$3010 mem32[$3020]=$80000001 cycles=232 pc=done
        .base   $1000
start:  lea     $2000,a0                ; 12
        movem.l (a0),d0-d2/a1           ; 12+4*8 = 44
        movem.w (16,a0),d3/a2           ; 16+2*4 = 24
        lea     $3010,a3                ; 12
        movem.l d0-d1/a3,-(a3)          ; 8+3*8 = 32
        lea     $3004,a4                ; 12
        movem.l (a4)+,d4-d6             ; 12+3*8 = 36
        movem.w d3/a2,$3020.w           ; 12+2*4 = 20
done:   bra.s   done
        .org    $2000
        .long   $11111111,$22222222,$33333333,$4444
        .word   $8000,$0001
