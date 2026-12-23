; TEST black-screen report names what a waiting loop waits for (plans/17): the master polls VDP1's EDSR for the draw end flag without ever starting a drawing
; DISC
; REPORT waiting for VDP1's EDSR (drawing ended) flag CEF (EDSR (drawing ended) at 0x25D00010)
; REPORT Short note: WAITS ON VDP1 CEF
        .base   0x06004000
start:  mov.l   p_edsr,r5
w:      mov.w   @r5,r0
        tst     #2,r0
        bt      w
here:   bra     here
        nop
        .align  4
p_edsr: .long   0x25D00010
