; TEST interrupt priority: highest level first, DIVU before DMAC on a tie, no lower level inside a handler
; ENTRY h_div
; ENTRY h_dma
; ENTRY h_wdt
; EXPECT mem8[0x4000]=1 mem8[0x4001]=2 mem8[0x4002]=3 r9=3 r15=0xF0000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov.l   p_log,r10       ; log pointer
        mov     #0,r9
        mov.l   p_ipra,r0
        mov.w   r0,@(0xE2,gbr)  ; IPRA: DIVU 5, DMAC 5, WDT 9
        mov     #70,r0
        mov.l   r0,@(0x10C,gbr) ; VCRDIV 70
        mov     #71,r0
        mov.l   r0,@(0x1A0,gbr) ; VCRDMA0 71
        mov.l   p_vcrwdt,r0
        mov.w   r0,@(0xE4,gbr)  ; WDT ITI 72
        ; DIVU overflow (interrupt enabled)
        mov     #2,r0
        mov.l   r0,@(0x108,gbr)
        mov     #0,r0
        mov.l   r0,@(0x100,gbr)
        mov.l   r0,@(0x104,gbr) ; 0 / 0
        ; a one-long DMA with IE: done after 2 cycles
        mov.l   p_src,r0
        mov.l   r0,@(0x180,gbr)
        mov.l   r0,@(0x184,gbr)
        mov     #1,r0
        mov.l   r0,@(0x188,gbr)
        mov.l   p_chcr,r0
        mov.l   r0,@(0x18C,gbr)
        mov     #1,r0
        mov.l   r0,@(0x1B0,gbr)
        ; WDT: overflow soon
        mov.l   p_cnt,r0
        mov.w   r0,@(0x80,gbr)
        mov.l   p_csr,r0
        mov.w   r0,@(0x80,gbr)
        ; wait (masked) until all three have happened
        mov     #50,r1
w:      dt      r1
        bf      w
        mov     #0,r0
        ldc     r0,sr           ; now all three are pending
        nop
        mov.l   r0,@-r15        ; first event point after the unmask
        mov.l   @r15+,r0
        mov     #-16,r0
        ldc     r0,sr
        sleep
h_wdt:  mov     #1,r0
        mov.b   r0,@r10         ; WDT (level 9) first
        add     #1,r10
        add     #1,r9
        mov.b   @(0x80,gbr),r0  ; OVF clears only after a read (plans/20)
        mov.l   p_stopwdt,r0
        mov.w   r0,@(0x80,gbr)  ; stop and clear
        rte
        nop
h_div:  mov     #2,r0
        mov.b   r0,@r10
        add     #1,r10
        add     #1,r9
        mov     #0,r0
        mov.l   r0,@(0x108,gbr) ; clear OVF and OVFIE
        rte
        nop
h_dma:  mov     #3,r0
        mov.b   r0,@r10
        add     #1,r10
        add     #1,r9
        mov.l   @(0x18C,gbr),r0 ; read TE, then clear it
        mov     #0,r0
        mov.l   r0,@(0x18C,gbr)
        rte
        nop
        .align  4
p_onchip: .long 0xFFFFFE00
p_log:  .long   0x4000
p_ipra: .long   0x5590
p_vcrwdt: .long 0x4800
p_src:  .long   0x4100
p_chcr: .long   0x5A05
p_cnt:  .long   0x5AFE
p_csr:  .long   0xA520
p_stopwdt: .long 0xA500
vectors:
        .space  70*4
        .long   h_div, h_dma, h_wdt
