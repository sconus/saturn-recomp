; TEST cmp, cmpi, cmpm, cmpa: flags only, X kept
; EXPECT d0=5 a0=$2002 a1=$2006 a2=0 mem16[$3000]=$2714 mem16[$3002]=$2719 mem16[$3004]=$2710 mem16[$3006]=$2711 pc=done
        .base   $1000
start:  lea     $3000,a5
        move    #$10,ccr
        moveq   #5,d0
        cmp.l   #5,d0                   ; Z
        move    sr,(a5)+
        cmpi.w  #6,d0                   ; 5-6: N C
        move    sr,(a5)+
        lea     $2000,a0
        lea     $2004,a1
        cmpm.w  (a0)+,(a1)+             ; 103-102
        move    sr,(a5)+
        cmpa.w  #-1,a2                  ; 0 - FFFFFFFF: C
        move    sr,(a5)+
done:   bra.s   done
        .org    $2000
        .word   $0102,0,$0103
