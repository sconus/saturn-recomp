; TEST WDT interval timer: keyed writes (a wrong key is ignored), overflow interrupts, counter written with 0x5A
; ENTRY h_wdt
; EXPECT r1=0x18 r2=0x38 r9=3 r3=1 r4=0 r15=0xF0000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov.l   p_bad,r0
        mov.w   r0,@(0x80,gbr)  ; wrong key: ignored
        mov.b   @(0x80,gbr),r0
        extu.b  r0,r1           ; still 0x18 (reset value)
        mov.l   p_vcr,r0
        mov.w   r0,@(0xE4,gbr)  ; VCRWDT: ITI vector 90
        mov     #0x60,r0
        mov.w   r0,@(0xE2,gbr)  ; IPRA: WDT level 6
        mov.l   p_cnt,r0
        mov.w   r0,@(0x80,gbr)  ; WTCNT = 0xF0
        mov.l   p_csr,r0
        mov.w   r0,@(0x80,gbr)  ; WTCSR: TME, interval mode, clock / 2
        mov.b   @(0x80,gbr),r0
        extu.b  r0,r2           ; 0x38
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr
loop:   mov     #3,r0
        cmp/eq  r0,r9
        bf      loop
        mov.l   p_stop,r0
        mov.w   r0,@(0x80,gbr)  ; TME off: the counter goes back to 0
        mov.b   @(0x81,gbr),r0
        extu.b  r0,r4
        mov.b   @(0x80,gbr),r0  ; OVF stays clear after the handler
        tst     #0x80,r0
        movt    r3
        mov     #-16,r0
        ldc     r0,sr
        sleep
h_wdt:  mov.l   r0,@-r15
        mov.l   r6,@-r15
        add     #1,r9
        mov.b   @(0x80,gbr),r0
        extu.b  r0,r0
        and     #0x7F,r0
        mov.l   p_key,r6
        or      r6,r0
        mov.w   r0,@(0x80,gbr)  ; clear OVF
        mov.l   @r15+,r6
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_onchip: .long 0xFFFFFE00
p_bad:  .long   0x5520
p_vcr:  .long   0x5A00
p_cnt:  .long   0x5AF0
p_csr:  .long   0xA520
p_stop: .long   0xA500
p_key:  .long   0xA500
vectors:
        .space  90*4
        .long   h_wdt
