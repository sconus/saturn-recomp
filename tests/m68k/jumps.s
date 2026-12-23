; TEST jmp, jsr, lea, pea in each control mode; clocks
; EXPECT d0=$60 d1=$1FFFC a4=$2004 a5=$21FFC a0=$2000 a1=$2004 a2=$2008 a3=tgt d7=0 sp=$FFEF8
; EXPECT mem32[$FFEFC]=$2004 mem32[$FFEF8]=$1234 mem32[$FFEF4]=back cycles=228 pc=done
        .base   $1000
start:  lea     $2000.w,a0              ;  8
        lea     (4,a0),a1               ;  8
        moveq   #6,d0                   ;  4
        lea     (2,a0,d0.w),a2          ; 12
        lea     (tgt,pc),a3             ;  8
        move.l  #$1FFFC,d1              ; 12
        lea     (8,a0,d1.w),a4          ; 12: word index FFFC is -4
        lea     (0,a0,d1.l),a5          ; 12: long index is all of d1
        move.w  $2000.l,d2              ; 16: word read from abs.l is 12
        lsl.w   #4,d0                   ; 14: 6 + 2 per bit
        pea     (a1)                    ; 12
        pea     $1234.w                 ; 16
        jsr     (a3)                    ; 16, rts 16
back:   jmp     (skip,pc)               ; 10
        moveq   #1,d7
skip:   jmp     done                    ; 12
        moveq   #2,d7
done:   bra.s   done
tgt:    rts
