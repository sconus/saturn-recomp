; TEST two CPUs: the slave sums the top half of a table while the master sums the bottom half and DMA-copies it; each uses its own DIVU
; SLAVE slave
; EXPECT r9=2080 r10=176 s.r10=388 mem32[0x520C]=2080 mem32[0x5208]=1552 mem32[0x7000]=1 mem32[0x70FC]=64 r11=1
start:
        mov.l   p_tab,r1        ; fill 1..64
        mov     #1,r2
fill:   mov.l   r2,@r1
        add     #4,r1
        mov     #65,r0
        add     #1,r2
        cmp/eq  r0,r2
        bf      fill
        mov.l   p_go,r8
        mov     #1,r0
        mov.l   r0,@r8          ; release the slave
        ; DMA channel 0: the table to 0x7000, 64 longs
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov.l   p_tab,r0
        mov.l   r0,@(0x180,gbr)
        mov.l   p_7000,r0
        mov.l   r0,@(0x184,gbr)
        mov     #64,r0
        mov.l   r0,@(0x188,gbr)
        mov.l   p_chcr,r0
        mov.l   r0,@(0x18C,gbr)
        mov     #1,r0
        mov.l   r0,@(0x1B0,gbr)
        ; sum entries 1..32
        mov.l   p_tab,r1
        mov     #32,r3
        mov     #0,r9
s1:     mov.l   @r1+,r0
        add     r0,r9
        dt      r3
        bf      s1
        ; 528 / 3 with this CPU's DIVU
        mov     #3,r0
        mov.l   r0,@(0x100,gbr)
        mov     r9,r0
        mov.l   r0,@(0x104,gbr)
        mov.l   @(0x114,gbr),r0
        mov     r0,r10
dmaw:   mov.l   @(0x18C,gbr),r0
        tst     #2,r0
        bt      dmaw
        movt    r11
        add     #1,r11          ; 1: TE was seen
        ; wait for the slave
        mov.l   p_done,r8
w:      mov.l   @r8,r0
        tst     r0,r0
        bt      w
        mov.l   @(4,r8),r0
        add     r0,r9
        mov.l   r9,@(8,r8)
        sleep
slave:  mov.l   p_go,r8
sw:     mov.l   @r8,r0
        tst     r0,r0
        bt      sw
        mov.l   p_tab2,r1
        mov     #32,r3
        mov     #0,r9
s2:     mov.l   @r1+,r0
        add     r0,r9
        dt      r3
        bf      s2
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov     #4,r0
        mov.l   r0,@(0x100,gbr)
        mov     r9,r0
        mov.l   r0,@(0x104,gbr) ; 1552 / 4
        mov.l   @(0x114,gbr),r0
        mov     r0,r10
        mov.l   p_done,r8
        mov.l   r9,@(4,r8)
        mov     #1,r0
        mov.l   r0,@r8
        sleep
        .align  4
p_onchip: .long 0xFFFFFE00
p_tab:  .long   0x20006000
p_tab2: .long   0x20006080
p_7000: .long   0x7000
p_go:   .long   0x20005200
p_done: .long   0x20005204
p_chcr: .long   0x5A01
