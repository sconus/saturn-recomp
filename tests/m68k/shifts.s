; TEST shifts and rotates on registers: X N Z V C, count 0, count from a register
; EXPECT d0=0 d1=$C000 d2=$40C0 d3=$10 d4=1 d5=0 d6=$21 d7=$34567809 mem16[$2000]=2
; EXPECT mem16[$3000]=$270A mem16[$3002]=$2713 mem16[$3004]=$2719 mem16[$3006]=$2711 mem16[$3008]=$2711
; EXPECT mem16[$300A]=$2700 mem16[$300C]=$2715 mem16[$300E]=$2715 mem16[$3010]=$2710 mem16[$3012]=$2710
; EXPECT mem16[$3014]=$2704 mem16[$3016]=$2713 mem16[$3018]=$270A mem16[$301A]=$2700 mem8[$2010]=1 pc=done
        .base   $1000
start:  lea     $3000,a5
        move.w  #$4001,d0
        asl.w   #1,d0                   ; 8002: N V
        move    sr,(a5)+
        asl.w   #1,d0                   ; 0004: X V C
        move    sr,(a5)+
        move.w  #$8001,d1
        asr.w   #1,d1                   ; C000: X N C
        move    sr,(a5)+
        move.w  #$8001,d2
        lsr.w   #1,d2                   ; 4000: X C
        move    sr,(a5)+
        move.l  #$F0000001,d3
        lsl.l   #4,d3                   ; 10: X C
        move    sr,(a5)+
        move    #$10,ccr
        moveq   #0,d4
        roxl.b  #1,d4                   ; X in: 01
        move    sr,(a5)+
        move.w  #1,d5
        roxr.w  #1,d5                   ; 0: X Z C
        move    sr,(a5)+
        move    #$10,ccr
        moveq   #0,d6
        roxr.w  d6,d5                   ; count 0: C = X
        move    sr,(a5)+
        move.l  #$12345678,d7
        rol.l   #8,d7                   ; 34567812, X kept
        move    sr,(a5)+
        ror.b   #1,d7                   ; 12 -> 09
        move    sr,(a5)+
        moveq   #33,d6
        lsl.l   d6,d0                   ; 4 << 33 = 0
        move    sr,(a5)+
        lea     $2000,a0
        asl     (a0)                    ; 8001 -> 0002: X V C
        move    sr,(a5)+
        move.b  #$30,d2
        asl.b   #2,d2                   ; 30 -> C0: N V
        move    sr,(a5)+
        move.l  d4,-(sp)
        moveq   #-128,d4
        move    #$00,ccr
        roxl.b  #2,d4                   ; 80: out to X, X back in: 01, X C clear
        move    sr,(a5)+
        move.b  d4,$2010.w
        move.l  (sp)+,d4
done:   bra.s   done
        .org    $2000
        .word   $8001
