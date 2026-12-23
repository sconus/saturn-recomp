; TEST addx and subx: X in, Z only cleared, register and -(An) forms
; EXPECT d0=2 d1=0 d4=0 d6=2 a0=$2000 a1=$2004 mem32[$2004]=$00040000
; EXPECT mem16[$3000]=$2700 mem16[$3002]=$2704 mem16[$3004]=$2700 mem16[$3006]=$2700 mem16[$3008]=$2700 pc=done
        .base   $1000
start:  lea     $3000,a5
        moveq   #1,d0                   ; d0:d1 = 1:FFFFFFFF
        moveq   #-1,d1
        moveq   #0,d2                   ; d2:d3 = 0:1
        moveq   #1,d3
        move    #$04,ccr
        add.l   d3,d1                   ; 0, X=1
        addx.l  d2,d0                   ; 1+0+1 = 2, Z cleared
        move    sr,(a5)+
        moveq   #0,d4
        moveq   #0,d5
        move    #$04,ccr
        addx.l  d5,d4                   ; 0: Z stays 1
        move    sr,(a5)+
        moveq   #5,d6
        moveq   #2,d7
        move    #$10,ccr
        subx.b  d7,d6                   ; 5-2-1 = 2
        move    sr,(a5)+
        lea     $2004,a0
        lea     $2008,a1
        move    #$04,ccr
        addx.w  -(a0),-(a1)             ; 8000+8000 = 0000, X=1 C=1 V=1, Z stays
        addx.w  -(a0),-(a1)             ; 1+2+1 = 4, Z cleared
        move    sr,(a5)+
        moveq   #0,d4
        move    #$00,ccr
        addx.l  d5,d4                   ; 0 with Z clear before: Z stays 0
        move    sr,(a5)+
done:   bra.s   done
        .org    $2000
        .word   $0001,$8000,$0002,$8000
