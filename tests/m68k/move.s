; TEST move: every source and destination mode, sizes, flags, clocks
; EXPECT d0=$12345678 d1=$CAFEBABE d2=$304 d3=$BEEF d4=$CAFEBABE d5=$CAFE d6=$BA d7=$102
; EXPECT a0=$2002 a1=$2016 a2=$3004 a3=$2002
; EXPECT mem32[$2010]=$CAFE5678 mem32[$2014]=$BEEF7800 mem32[$2018]=$00BA0000 mem32[$201C]=$12345678
; EXPECT mem32[$3000]=$BABE0102 mem32[$3004]=$20020102 mem8[$3010]=$80
; EXPECT sr=$2718 cycles=368 pc=done
        .base   $1000
start:  move.l  #$12345678,d0           ; #imm             12
        move.l  (data,pc),d1            ; d16(PC)          16
        moveq   #2,d7                   ;                   4
        move.w  (near,pc,d7.w),d2       ; d8(PC,Xn)        14
        move.w  $2004.w,d3              ; abs.w            12
        move.l  $2000,d4                ; abs.l            20
        lea     $2000,a0                ;                  12
        move.w  (a0)+,d5                ; (An)+             8
        addq.l  #1,a0                   ;                   8
        move.b  -(a0),d6                ; -(An)            10
        move.w  (2,a0,d7.w),d7          ; d8(An,Xn)        14
        move.l  a0,a3                   ; movea.l           4
        lea     $2010,a1                ;                  12
        move.w  d5,(a1)                 ; to (An)           8
        move.w  d0,(2,a1)               ; to d16(An)       12
        addq.l  #4,a1                   ;                   8
        move.w  d3,(a1)+                ; to (An)+          8
        move.b  d0,(a1)                 ;                   8
        suba.l  a2,a2                   ;                   8
        move.b  d6,($17,a2,a3.w)        ; to d8(An,Xn)     14
        move.l  d0,$201C                ; to abs.l         20
        move.w  (a0),$3000.w            ; (An) to abs.w    16
        move.w  (4,a0),$3002.w          ; d16(An)          20
        lea     $3008,a2                ;                  12
        move.w  d7,-(a2)                ; to -(An)          8
        move.w  a3,-(a2)                ; An source         8
        move    #$1F,ccr                ;                  16
        move.b  #$80,$3010.w            ; N=1, V=C=0, X kept 16
done:   bra.s   done
near:   .word   $0102,$0304
        .org    $2000
data:   .long   $CAFEBABE
        .word   $BEEF,$0102
