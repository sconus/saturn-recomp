; TEST move to/from SR and CCR, andi/ori/eori to CCR and SR
; EXPECT d1=$271F mem16[$3000]=$271E mem16[$3002]=$2701 mem16[$3004]=$2701 mem16[$3006]=$2500 mem16[$3008]=$2000 mem16[$300A]=$2301 mem16[$300C]=$2710 pc=done
        .base   $1000
start:  lea     $3000,a5
        move.w  #$FFFF,d0
        move    d0,ccr                  ; only the CCR bits
        move    sr,d1
        andi    #$FE,ccr
        move    sr,(a5)+
        eori    #$1F,ccr                ; 1E ^ 1F = 01
        move    sr,(a5)+
        ori     #$01,ccr
        move    sr,(a5)+
        move    #$2500,sr
        move    sr,(a5)+
        andi    #$F8FF,sr
        move    sr,(a5)+
        ori     #$0301,sr
        move    sr,(a5)+
        eori    #$0411,sr               ; 2301 ^ 0411 = 2710
        move    sr,(a5)+
done:   bra.s   done
