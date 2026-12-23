; ERROR misaligned literal
start:  mov.l lit,r1
        sleep
        .align 4
        .word 0
lit:    .word 1, 2
