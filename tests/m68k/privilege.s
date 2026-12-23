; TEST usp moves, user mode, privilege violation (stacked PC = the instruction)
; VECTOR 8 priv
; EXPECT a1=$8000 d4=0 d5=0 d6=bad sr=0 usp=$8000 ssp=$FFF00 sp=$8000 pc=done
        .base   $1000
start:  lea     $8000,a0
        move    a0,usp
        move    usp,a1
        move    #$0000,sr               ; to user mode
        move    sr,d4                   ; allowed in user mode on the 68000
bad:    move    #$2700,sr               ; privilege violation
done:   bra.s   done
priv:   move.l  (2,sp),d6
        move.w  (sp),d5
        addq.l  #4,(2,sp)
        rte
