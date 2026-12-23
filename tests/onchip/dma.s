; TEST DMAC: long copy (TE polled), byte copy with fixed source and decrementing destination, 16-byte copy with end interrupt
; ENTRY h_dma
; EXPECT mem32[0x3000]=0x11111110 mem32[0x303C]=0x1111111F
; EXPECT mem8[0x3107]=0xAB mem8[0x3100]=0xAB mem8[0x3108]=0 mem8[0x30FF]=0
; EXPECT mem32[0x3200]=0x22222220 mem32[0x323C]=0x2222222F r9=1 r1=0 r2=1 r3=0x3240 r15=0xF0000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_onchip,r0
        ldc     r0,gbr
        ; fill the sources: 16 longs 0x11111110+i at 0x2000, 16 longs 0x22222220+i at 0x2100
        mov.l   p_2000,r1
        mov.l   p_1111,r2
        mov.l   p_2222,r3
        mov     #16,r4
fill:   mov.l   r2,@r1
        mov     #64,r0
        add     r1,r0
        add     #64,r0
        add     #64,r0
        add     #64,r0
        mov.l   r3,@r0          ; +0x100
        add     #1,r2
        add     #1,r3
        dt      r4
        bf/s    fill
        add     #4,r1
        mov     #-85,r0         ; 0xAB
        mov.l   p_2400,r1
        mov.b   r0,@r1
        ; channel 0: 16 longs 0x2000 -> 0x3000, both incrementing
        mov.l   p_2000,r0
        mov.l   r0,@(0x180,gbr) ; SAR0
        mov.l   p_3000,r0
        mov.l   r0,@(0x184,gbr) ; DAR0
        mov     #16,r0
        mov.l   r0,@(0x188,gbr) ; TCR0
        mov.l   p_ch_long,r0
        mov.l   r0,@(0x18C,gbr) ; CHCR0: dest +, src +, long, auto request, DE
        mov     #1,r0
        mov.l   r0,@(0x1B0,gbr) ; DMAOR: DME starts it
poll:   mov.l   @(0x18C,gbr),r0
        tst     #2,r0           ; TE?
        bt      poll
        mov.l   @(0x188,gbr),r0
        mov     r0,r1           ; TCR0 is 0 at the end
        ; channel 1: 8 bytes, source fixed at 0x2400, destination down from 0x3107
        mov.l   p_2400,r0
        mov.l   r0,@(0x190,gbr)
        mov.l   p_3107,r0
        mov.l   r0,@(0x194,gbr)
        mov     #8,r0
        mov.l   r0,@(0x198,gbr)
        mov.l   p_ch_byte,r0
        mov.l   r0,@(0x19C,gbr) ; CHCR1: dest -, src fixed, byte, auto, DE
poll1:  mov.l   @(0x19C,gbr),r0
        tst     #2,r0
        bt      poll1
        ; channel 0 again: 16-byte units, 0x2100 -> 0x3200, end interrupt
        mov     #0,r0
        mov.l   r0,@(0x18C,gbr) ; clear TE and DE
        mov.l   p_0100,r0
        mov.w   r0,@(0xE2,gbr)  ; IPRA: DMAC level 1
        mov     #95,r0
        mov.l   r0,@(0x1A0,gbr) ; VCRDMA0 = 95
        mov.l   p_2100,r0
        mov.l   r0,@(0x180,gbr)
        mov.l   p_3200,r0
        mov.l   r0,@(0x184,gbr)
        mov     #16,r0
        mov.l   r0,@(0x188,gbr) ; 16 longs = 4 units of 16 bytes
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr
        mov.l   p_ch_16,r0
        mov.l   r0,@(0x18C,gbr) ; CHCR0: 16-byte, IE, DE
        sleep                   ; until the end interrupt
        mov.l   @(0x1B0,gbr),r0
        mov     r0,r2           ; DMAOR: still just DME
        mov.l   @(0x184,gbr),r0
        mov     r0,r3           ; DAR0 has moved on by 64 bytes
        mov     #-16,r0
        ldc     r0,sr
        sleep
h_dma:  mov.l   r0,@-r15
        add     #1,r9
        mov.l   @(0x18C,gbr),r0
        and     #0xFD,r0        ; clear TE (low byte only matters here)
        mov.l   r0,@(0x18C,gbr)
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_onchip: .long 0xFFFFFE00
p_2000: .long   0x2000
p_2100: .long   0x2100
p_2400: .long   0x2400
p_3000: .long   0x3000
p_3107: .long   0x3107
p_3200: .long   0x3200
p_1111: .long   0x11111110
p_2222: .long   0x22222220
p_0100: .long   0x0100
p_ch_long: .long 0x5A01
p_ch_byte: .long 0x8201
p_ch_16: .long  0x5E05
vectors:
        .space  95*4
        .long   h_dma
