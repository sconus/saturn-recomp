; TEST nop, clrmac, sett/clrt, and pc after sleep is the next instruction
; EXPECT mach=0 macl=0 t=1 pc=after r1=2
start:
        mov     #1,r1
        lds     r1,mach
        lds     r1,macl
        nop
        clrmac
        clrt
        sett
        add     #1,r1
        sleep
after:  add     #1,r1
        sleep
