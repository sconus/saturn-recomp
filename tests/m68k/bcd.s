; TEST abcd, sbcd, nbcd: decimal results, X and C, Z only cleared, N = bit 7
; EXPECT d0=$83 d1=$FA d2=$FFFFFF00 d4=$14 d6=$75 mem16[$2002]=$4700 a0=$2000 a1=$2002
; EXPECT mem16[$3000]=$2708 mem16[$3002]=$2711 mem16[$3004]=$2700 mem16[$3006]=$2711 mem16[$3008]=$2700 mem16[$300A]=$2719 pc=done
        .base   $1000
start:  lea     $3000,a5
        moveq   #$45,d0
        moveq   #$38,d1
        move    #$04,ccr
        abcd    d1,d0                   ; 83
        move    sr,(a5)+
        moveq   #$99-$100,d2
        moveq   #1,d3
        abcd    d3,d2                   ; 00, carry
        move    sr,(a5)+
        moveq   #$20,d4
        moveq   #$05,d5
        sbcd    d5,d4                   ; 20-05-1 = 14
        move    sr,(a5)+
        moveq   #$25,d6
        move    #$04,ccr
        nbcd    d6                      ; 0-25 = 75, borrow
        move    sr,(a5)+
        lea     $2002,a0
        lea     $2004,a1
        move    #$04,ccr
        abcd    -(a0),-(a1)             ; 99+01 = 00 carry
        abcd    -(a0),-(a1)             ; 12+34+1 = 47
        move    sr,(a5)+
        moveq   #$05,d1
        moveq   #$8F-$100,d3
        move    #$00,ccr
        abcd    d3,d1                   ; not decimal: 05+8F = 9A (6 added), above 99: FA, carry
        move    sr,(a5)+
done:   bra.s   done
        .org    $2000
        .byte   $12,$99,$34,$01
