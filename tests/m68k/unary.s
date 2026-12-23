; TEST clr, neg, negx, not, tst, tas
; EXPECT d0=$12340000 d1=$FB d2=$80000000 d3=$FFFFFFFF d4=0 d5=$FFFF mem8[$2000]=$80
; EXPECT mem16[$3000]=$2704 mem16[$3002]=$2719 mem16[$3004]=$271B mem16[$3006]=$2719 mem16[$3008]=$2704
; EXPECT mem16[$300A]=$2708 mem16[$300C]=$2704 mem16[$300E]=$2704 mem16[$3010]=$2708 pc=done
        .base   $1000
start:  lea     $3000,a5
        move.l  #$12345678,d0
        clr.w   d0
        move    sr,(a5)+
        moveq   #5,d1
        neg.b   d1                      ; FB
        move    sr,(a5)+
        move.l  #$80000000,d2
        neg.l   d2                      ; 80000000: X N V C
        move    sr,(a5)+
        move    #$14,ccr
        moveq   #0,d3
        negx.l  d3                      ; 0-0-1
        move    sr,(a5)+
        move    #$04,ccr
        moveq   #0,d4
        negx.w  d4                      ; 0: Z stays
        move    sr,(a5)+
        moveq   #0,d5
        not.w   d5
        move    sr,(a5)+
        lea     $2000,a0
        tst.b   (a0)
        move    sr,(a5)+
        tas     (a0)                    ; was 00
        move    sr,(a5)+
        tas     (a0)                    ; was 80
        move    sr,(a5)+
done:   bra.s   done
