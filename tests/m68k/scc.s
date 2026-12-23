; TEST the 16 conditions (Scc) for four CCR values
; EXPECT mem32[$3000]=$FF00FF00 mem32[$3004]=$FF00FF00 mem32[$3008]=$FF00FF00 mem32[$300C]=$FF00FF00
; EXPECT mem32[$3010]=$FF0000FF mem32[$3014]=$FF0000FF mem32[$3018]=$FF00FF00 mem32[$301C]=$FF0000FF
; EXPECT mem32[$3020]=$FF0000FF mem32[$3024]=$00FFFF00 mem32[$3028]=$00FF00FF mem32[$302C]=$FF00FF00
; EXPECT mem32[$3030]=$FF00FF00 mem32[$3034]=$FF00FF00 mem32[$3038]=$FF0000FF mem32[$303C]=$00FF00FF
; EXPECT d7=$FFFF pc=done
        .base   $1000
start:  lea     table,a1
        lea     $3000,a0
        moveq   #3,d7
loop:   move    (a1)+,ccr
        st      (a0)+
        sf      (a0)+
        shi     (a0)+
        sls     (a0)+
        scc     (a0)+
        scs     (a0)+
        sne     (a0)+
        seq     (a0)+
        svc     (a0)+
        svs     (a0)+
        spl     (a0)+
        smi     (a0)+
        sge     (a0)+
        slt     (a0)+
        sgt     (a0)+
        sle     (a0)+
        dbra    d7,loop
done:   bra.s   done
table:  .word   $00,$04,$0B,$08
