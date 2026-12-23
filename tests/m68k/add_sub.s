; TEST add, addi, addq, sub, subi: results and X N Z V C
; EXPECT d0=$80000000 d1=0 d2=$7F d3=$FFFFFFFF d4=0 a5=$3010
; EXPECT mem16[$3000]=$270A mem16[$3002]=$2715 mem16[$3004]=$2702 mem16[$3006]=$2719
; EXPECT mem16[$3008]=$270A mem16[$300A]=$2717 mem16[$300C]=$2700 mem16[$300E]=$2719
; EXPECT mem16[$2000]=8 mem32[$2004]=$FFFFFFFF pc=done
        .base   $1000
start:  lea     $3000,a5
        move.l  #$7FFFFFFF,d0
        addq.l  #1,d0                   ; 80000000: N V
        move    sr,(a5)+
        move.w  #$FFFF,d1
        addi.w  #1,d1                   ; 0000: X Z C
        move    sr,(a5)+
        move.b  #$80,d2
        sub.b   #1,d2                   ; 7F: V
        move    sr,(a5)+
        moveq   #1,d3
        sub.l   #2,d3                   ; FFFFFFFF: X N C
        move    sr,(a5)+
        move.w  #$4000,d4
        add.w   d4,d4                   ; 8000: N V
        move    sr,(a5)+
        add.w   d4,d4                   ; 0000: X Z V C
        move    sr,(a5)+
        lea     $2000,a0
        moveq   #3,d5
        add.w   d5,(a0)                 ; 5+3 = 8
        move    sr,(a5)+
        subi.l  #$10,(4,a0)             ; F-10 = FFFFFFFF: X N C
        move    sr,(a5)+
done:   bra.s   done
        .org    $2000
        .word   5,0
        .long   $F
