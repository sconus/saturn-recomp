; TEST a fast WDT interrupt lands on exact event points while the main loop calls, returns and jumps; the handler adds up the interrupted PCs
; ENTRY h_wdt
; ENTRY sub2
; EXPECT r1=1 r2=0 r15=0xF0000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov     #0x30,r0
        mov.w   r0,@(0xE2,gbr)  ; IPRA: WDT level 3
        mov.l   p_vcr,r0
        mov.w   r0,@(0xE4,gbr)  ; ITI vector 90
        mov.l   p_cnt,r0
        mov.w   r0,@(0x80,gbr)  ; WTCNT = 0xF0: overflow every 32 cycles
        mov.l   p_csr,r0
        mov.w   r0,@(0x80,gbr)  ; TME, interval, clock / 2
        mov     #0,r9
        mov     #0,r8
        mov     #0,r4
        mov     #0,r5
        mov     #0,r0
        ldc     r0,sr
        mov     #100,r6
loop:   bsr     sub1
        nop
        mov.l   p_sub2,r3
        jsr     @r3
        nop
        dt      r6
        bf      loop
        mov     #-16,r0
        ldc     r0,sr
        mov.l   p_stop,r0
        mov.w   r0,@(0x80,gbr)
        mov     #20,r0
        cmp/hi  r0,r9           ; more than 20 interrupts
        movt    r1
        tst     r8,r8           ; the PC sum is not 0
        movt    r2
        sleep
sub1:   add     #1,r4
        add     #1,r5
        add     r4,r5
        rts
        nop
sub2:   add     #3,r4
        shll    r4
        shlr    r4
        rts
        add     r4,r5
h_wdt:  mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   @(8,r15),r1     ; the interrupted PC
        add     r1,r8
        add     #1,r9
        mov.l   p_cnt,r0
        mov.w   r0,@(0x80,gbr)  ; reload WTCNT
        mov.b   @(0x80,gbr),r0  ; read OVF, then clear it
        mov.l   p_csr,r0
        mov.w   r0,@(0x80,gbr)
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_onchip: .long 0xFFFFFE00
p_vcr:  .long   0x5A00
p_cnt:  .long   0x5AF0
p_csr:  .long   0xA520
p_stop: .long   0xA500
p_sub2: .long   sub2
vectors:
        .space  90*4
        .long   h_wdt
