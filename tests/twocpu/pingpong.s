; TEST two CPUs: five round trips through the FRT input-capture lines (MINIT/SINIT), counted by interrupt handlers on both sides
; SLAVE slave
; ENTRY m_ici
; ENTRY s_ici
; EXPECT r9=5 s.r9=5 r7=5 s.r7=5 r15=0xF0000 s.r15=0xE0000
start:
        mova    m_vectors,r0
        ldc     r0,vbr
        bsr     frt_setup
        nop
        mov.l   p_ready,r2
mr:     mov.l   @r2,r0          ; wait until the slave can take interrupts
        tst     r0,r0
        bt      mr
        mov.l   p_minit,r1      ; pulses the slave's input capture
        mov     #0,r7
ping:   add     #1,r7
        mov.w   r0,@r1
mw:     cmp/eq  r7,r9           ; until the slave's answer has been counted
        bf      mw
        mov     #5,r0
        cmp/eq  r0,r7
        bf      ping
        mov     #-16,r0
        ldc     r0,sr
        sleep
slave:  mova    s_vectors,r0
        ldc     r0,vbr
        bsr     frt_setup
        nop
        mov.l   p_ready,r2
        mov     #1,r0
        mov.l   r0,@r2
        mov.l   p_sinit,r1      ; pulses the master's input capture
        mov     #0,r7
pong:   add     #1,r7
sw:     cmp/eq  r7,r9           ; until the master's ping has been counted
        bf      sw
        mov.w   r0,@r1
        mov     #5,r0
        cmp/eq  r0,r7
        bf      pong
        mov     #-16,r0
        ldc     r0,sr
        sleep
frt_setup:
        mov.l   p_onchip,r0
        ldc     r0,gbr
        mov.l   p_0800,r0
        mov.w   r0,@(0x60,gbr)  ; IPRB: FRT level 8
        mov.l   p_vcrc,r0
        mov.w   r0,@(0x66,gbr)  ; VCRC: ICI vector 80
        mov     #-128,r0
        mov.b   r0,@(0x10,gbr)  ; TIER: ICIE
        mov     #0,r9
        mov     #0,r0
        rts
        ldc     r0,sr
m_ici:  mov.l   r0,@-r15
        add     #1,r9
        mov.b   @(0x11,gbr),r0
        and     #0x7F,r0
        mov.b   r0,@(0x11,gbr)  ; clear ICF
        mov.l   @r15+,r0
        rte
        nop
s_ici:  mov.l   r0,@-r15
        add     #1,r9
        mov.b   @(0x11,gbr),r0
        and     #0x7F,r0
        mov.b   r0,@(0x11,gbr)
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_onchip: .long 0xFFFFFE00
p_0800: .long   0x0800
p_vcrc: .long   0x5000
p_minit: .long  0x21000000
p_sinit: .long  0x21800000
p_ready: .long  0x20005400
m_vectors:
        .space  80*4
        .long   m_ici
s_vectors:
        .space  80*4
        .long   s_ici
