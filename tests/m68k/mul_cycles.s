; TEST mulu and muls clocks: 38 + 2n (n = ones, or 01/10 pairs for muls)
; EXPECT d0=$FFFE0001 d1=0 d2=0 d3=0 sr=$2704 cycles=306 pc=done
        .base   $1000
start:  move.w  #$FFFF,d0               ;  8
        mulu    #$FFFF,d0               ; 38+32+4 = 74
        muls    #$5555,d1               ; 38+32+4 = 74
        muls    #$AAAA,d2               ; 38+30+4 = 72
        muls    d3,d3                   ; 38
done:   bra.s   done
