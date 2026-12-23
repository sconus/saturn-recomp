; TEST SMPC INTBACK from a program: status, then pad data after a continue, each delivered by the SMPC interrupt through the SCU
; SATURN pad1=0x8C00 pad2=none
; ENTRY h_smpc
; EXPECT r9=2 r7=0 r6=0x10 r15=0x06004000
; EXPECT mem32[0x06000400]=0x00200061 mem32[0x06000404]=0x01000000 mem32[0x06000408]=0x00043500 mem32[0x0600040C]=0
; EXPECT mem32[0x06000410]=0xF10273FF mem32[0x06000414]=0xF0000000 mem16[0x06000420]=0x6FC0
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_scu,r10
        mov.l   v_ims,r0
        mov.l   r0,@r10         ; IMS: only the SMPC interrupt
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr
w0:     mov.b   @(0x63,gbr),r0  ; wait until SF is clear
        tst     #1,r0
        bf      w0
        mov     #1,r0
        mov.b   r0,@(0x63,gbr)  ; SF = 1
        mov.b   r0,@(0x01,gbr)  ; IREG0: status
        mov     #8,r0
        mov.b   r0,@(0x03,gbr)  ; IREG1: pad data too, 15-byte mode
        mov     #-16,r0
        mov.b   r0,@(0x05,gbr)  ; IREG2 = 0xF0
        mov     #0x10,r0
        mov.b   r0,@(0x1F,gbr)  ; COMREG: INTBACK
loop:   sleep
        mov     r9,r0
        cmp/eq  #2,r0
        bf      loop
        mov.b   @(0x63,gbr),r0
        mov     r0,r7           ; SF at the end
        mov.b   @(0x5F,gbr),r0
        extu.b  r0,r6           ; OREG31
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_smpc: mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   r2,@-r15
        mov.l   r3,@-r15
        add     #1,r9
        mov.l   p_buf,r1
        mov.l   p_sr,r2
        add     r9,r2
        mov.b   @(0x61,gbr),r0
        mov.b   r0,@r2          ; SR of this batch
        tst     #0x80,r0        ; SR bit 7 set: pad data, clear: status (how SGL tells them apart)
        bt      h1
        add     #16,r1          ; pad data after the status
h1:     mov.l   p_oreg,r2
        mov     #16,r3
h2:     mov.b   @r2,r0
        mov.b   r0,@r1
        add     #2,r2
        add     #1,r1
        dt      r3
        bf      h2
        mov     r9,r0
        cmp/eq  #1,r0
        bf      h3
        mov     #-128,r0
        mov.b   r0,@(0x01,gbr)  ; IREG0 = 0x80: continue
h3:     mov.l   v_clr7,r0
        mov.l   r0,@(4,r10)     ; IST: clear the SMPC bit
        mov.l   @r15+,r3
        mov.l   @r15+,r2
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_icr:  .long   0xFFFFFEE0
p_scu:  .long   0x25FE00A0
v_ims:  .long   0xBF7F
v_clr7: .long   0xFFFFFF7F
p_smpc: .long   0x20100000
p_oreg: .long   0x20100021
p_buf:  .long   0x26000400
p_sr:   .long   0x2600041F      ; + batch number
vectors:
        .space  0x47*4
        .long   h_smpc
