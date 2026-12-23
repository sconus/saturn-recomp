; TEST and, or, eor, not, andi, ori, eori on registers and memory
; EXPECT d0=0 d3=$007B00FF d4=$F000F0FF mem16[$2000]=$007B
; EXPECT mem16[$3000]=$2708 mem16[$3002]=$2708 mem16[$3004]=$2704 mem16[$3006]=$2700 mem16[$3008]=$2708
; EXPECT mem16[$300A]=$2708 mem16[$300C]=$2700 mem16[$300E]=$2700 mem16[$3010]=$2708 pc=done
        .base   $1000
start:  lea     $3000,a5
        lea     $2000,a0
        move.l  #$F0F0F0F0,d0
        and.l   #$FF00FF00,d0           ; F000F000
        move    sr,(a5)+
        move.w  #$00FF,d1
        or.w    d1,d0                   ; F000F0FF
        move    sr,(a5)+
        move.l  d0,d4
        eor.l   d4,d0                   ; 0
        move    sr,(a5)+
        andi.w  #$0F0F,(a0)             ; 1234 -> 0204
        move    sr,(a5)+
        ori.b   #$80,(1,a0)             ; 04 -> 84
        move    sr,(a5)+
        eori.w  #$FFFF,(a0)             ; 0284 -> FD7B
        move    sr,(a5)+
        move.w  #$00FF,d2
        and.w   d2,(a0)                 ; 007B
        move    sr,(a5)+
        or.l    (a0),d3                 ; 007B0000
        move    sr,(a5)+
        not.b   d3                      ; 007B00FF
        move    sr,(a5)+
done:   bra.s   done
        .org    $2000
        .word   $1234
