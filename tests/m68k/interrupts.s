; TEST interrupts: autovector, mask, STOP woken by a timed level, level 7 edge through mask 7; clocks
; VECTOR 26 lvl2
; VECTOR 31 nmi
; EXPECT d0=2 d1=$2000 d2=1 d3=$2200 cycles=2234 stopped=0 pc=done
        .base   $1000
start:  move    #$2000,sr
        move.w  #2,$FF0000              ; level 2: taken after this
        move    #$2300,sr
        move.w  #2,$FF0000              ; masked
        nop
        move.w  #0,$FF0000
        move.w  #2,$FF0002              ; level 2 at clock 2000
        move.l  #2000,$FF0004
        stop    #$2000
        move    #$2700,sr               ; 16
        move.w  #7,$FF0000              ; 20, then the level 7 edge
done:   bra.s   done
lvl2:   move.w  #0,$FF0000              ; 20
        addq.l  #1,d0                   ;  8
        move.w  (sp),d1                 ;  8
        move    sr,d3                   ;  6
        rte                             ; 20
nmi:    addq.l  #1,d2
        move.w  #0,$FF0000
        rte
