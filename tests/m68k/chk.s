; TEST chk: in range, below zero (N=1), above the bound (N=0); stacked SR and PC
; VECTOR 6 chk_h
; EXPECT d7=2 a5=$300C mem32[$3000]=after1 mem16[$3004]=$2708 mem32[$3006]=after2 mem16[$300A]=$2700 pc=done
        .base   $1000
start:  lea     $3000,a5
        move.w  #5,d0
        chk     #10,d0
        move.w  #-1,d1
        chk     #10,d1
after1: move.w  #11,d2
        chk     #10,d2
after2: nop
done:   bra.s   done
chk_h:  addq.l  #1,d7
        move.l  (2,sp),(a5)+
        move.w  (sp),(a5)+
        rte
