; TEST the eight memory shifts and rotates (word, by one); clocks
; EXPECT mem32[$2000]=$C0000002 mem32[$2004]=$40000002 mem32[$2008]=$C0000003 mem32[$200C]=$C0000003
; EXPECT a0=$2010 sr=$2711 cycles=148 pc=done
        .base   $1000
start:  lea     $2000,a0                ; 12
        asr     (a0)+                   ; 12 each
        asl     (a0)+
        lsr     (a0)+
        lsl     (a0)+
        roxr    (a0)+                   ; X=1 from lsl
        roxl    (a0)+
        ror     (a0)+
        rol     (a0)+
done:   bra.s   done
        .org    $2000
        .word   $8001,$8001,$8001,$8001,$8001,$8001,$8001,$8001
