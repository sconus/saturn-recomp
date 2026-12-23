; TEST address error on a word read: the 7-word stack frame
; VECTOR 3 ae
; EXPECT mem16[$3000]=$0015 mem32[$3002]=$2001 mem16[$3006]=$3010 mem16[$3008]=$2700 mem32[$300A]=next
; EXPECT sp=$FFEF2 exceptions=1 pc=done
        .base   $1000
start:  lea     $2001,a0
        move.w  (a0),d0
next:   nop
done:   bra.s   done
ae:     move.w  (sp),$3000.w
        move.l  (2,sp),$3002.w
        move.w  (6,sp),$3006.w
        move.w  (8,sp),$3008.w
        move.l  (10,sp),$300A.w
        bra.s   done
