; TEST black-screen report names what a waiting loop waits for (plans/17): the master sets the SMPC's SF itself, sends no command, and polls SF through GBR
; DISC
; REPORT waiting for the SMPC's SF (command running) flag SF (SF (command running) at 0x20100063)
        .base   0x06004000
start:  mov.l   p_smpc,r0
        ldc     r0,gbr
        mov     #1,r0
        mov.b   r0,@(0x63,gbr)
w:      mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      w
here:   bra     here
        nop
        .align  4
p_smpc: .long   0x20100000
