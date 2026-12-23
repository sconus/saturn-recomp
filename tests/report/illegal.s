; TEST black-screen report: the program runs an illegal instruction; the BIOS stops there
; DISC
; REPORT the master CPU stopped on an illegal instruction or an address error (the address it saved is 0x06004006)
        .base   0x06004000
start:  nop
        nop
        nop
        .word   0xFFFD          ; not an SH-2 instruction
        nop
        bra     start
        nop
