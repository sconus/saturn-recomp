; TEST mulu, muls, divu, divs results; divide overflow; divide by zero
; VECTOR 5 zdiv
; EXPECT d0=$306 d1=$FFFFFFEB d2=$000537CD d3=$FFFEFFF2 d4=$10000 d7=1
; EXPECT mem16[$3000]=$270A mem32[$3002]=after mem16[$3006]=$270A pc=done
        .base   $1000
start:  move.w  #3,d0
        mulu    #$0102,d0               ; 306
        moveq   #-3,d1
        muls    #7,d1                   ; -21
        move.l  #100000,d2
        divu    #7,d2                   ; 14285 r 5
        move.l  #-100,d3
        divs    #7,d3                   ; -14 r -2
        move.l  #$10000,d4
        divu    #1,d4                   ; overflow: N V, d4 kept
        move    sr,$3006.w
        moveq   #0,d5
        move    #$0B,ccr                ; N V C (moveq cleared them); C must be cleared
        divu    d5,d6                   ; divide by zero: only C cleared
after:  nop
done:   bra.s   done
zdiv:   addq.l  #1,d7
        move.w  (sp),$3000.w
        move.l  (2,sp),$3002.w
        rte
