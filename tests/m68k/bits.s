; TEST btst, bchg, bclr, bset: Dn and # forms, bit number mod 32 / mod 8, Z only
; EXPECT d0=0 mem8[$2000]=2
; EXPECT mem16[$3000]=$2704 mem16[$3002]=$2700 mem16[$3004]=$2704 mem16[$3006]=$2700 mem16[$3008]=$2700
; EXPECT mem16[$300A]=$2700 mem16[$300C]=$2700 mem16[$300E]=$2704 mem16[$3010]=$2700 mem16[$3012]=$2700
; EXPECT mem16[$3014]=$2700 mem16[$3016]=$2704 pc=done
        .base   $1000
start:  lea     $3000,a5
        moveq   #0,d0
        bset    #31,d0                  ; was 0
        move    sr,(a5)+
        bset    #31,d0                  ; was 1
        move    sr,(a5)+
        moveq   #33,d1
        bchg    d1,d0                   ; bit 1, was 0
        move    sr,(a5)+
        bclr    #31,d0
        move    sr,(a5)+
        btst    #1,d0
        move    sr,(a5)+
        moveq   #1,d4
        bclr    d4,d0                   ; d0 = 0
        move    sr,(a5)+
        lea     $2000,a0
        bclr    #7,(a0)                 ; 81 -> 01
        move    sr,(a5)+
        moveq   #9,d2
        bset    d2,(a0)                 ; bit 1: 03
        move    sr,(a5)+
        btst    #0,(a0)
        move    sr,(a5)+
        bchg    #8,(a0)                 ; bit 0: 02
        move    sr,(a5)+
        moveq   #2,d3
        btst    d3,#4
        move    sr,(a5)+
        btst    #2,(near,pc)
        move    sr,(a5)+
done:   bra.s   done
near:   .byte   $08
        .org    $2000
        .byte   $81
