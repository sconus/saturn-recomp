; TEST an address error while stacking an address error halts; the first fault is kept
; EXPECT halted=1 fault_addr=$3001
        .base   $1000
start:  movea.l #$2001,a7               ; odd stack: stacking the frame faults
        move.w  $3001,d0                ; first address error
        nop
