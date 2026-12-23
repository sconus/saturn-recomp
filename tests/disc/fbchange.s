; TEST a VDP1 frame change asked for by the V-blank OUT handler and taken back by the next V-blank IN handler still happens: the change comes at the H-blank after the interrupt
; DISC
; EXPECT r9=0 r10=3 r11=4
        .base   0x06004000
start:  mov     #-16,r0
        ldc     r0,sr
        mov.l   p_vram,r1       ; the list: local coordinates 0,0, then the end
        mov.l   k_local,r0
        mov.l   r0,@r1
        mov     #0,r0
        mov.l   r0,@(0x0C,r1)
        mov.l   k_end,r0
        add     #0x20,r1
        mov.l   r0,@r1
        mov.l   p_vdp1,r8
        mov     #0,r0
        mov.w   r0,@r8          ; TVMR
        mov     #2,r0
        mov.w   r0,@(2,r8)      ; FBCR: manual, no change
        mov.w   r0,@(4,r8)      ; PTMR: draw at a change
        mov.l   p_setuint,r0    ; V-blank IN
        mov.l   @r0,r0
        mov.l   p_vbi,r5
        jsr     @r0
        mov     #0x40,r4
        mov.l   p_setuint,r0    ; V-blank OUT
        mov.l   @r0,r0
        mov.l   p_vbo,r5
        jsr     @r0
        mov     #0x41,r4
        mov.w   @(0x10,r8),r0   ; EDSR: nothing has been drawn
        extu.w  r0,r9
        mov.l   p_chgscuim,r0   ; unmask both
        mov.l   @r0,r0
        mov     #~3,r4
        jsr     @r0
        mov     #0,r5
        mov     #0,r0
        ldc     r0,sr
        mov.l   p_box,r1
        mov     #5,r2
wait:   mov.l   @r1,r0          ; five V-blank INs
        cmp/hs  r2,r0
        bf      wait
        mov     #-16,r0
        ldc     r0,sr
        mov.w   @(0x10,r8),r0   ; EDSR: this drawing and the one before ended
        extu.w  r0,r10
        mov.w   @(0x14,r8),r0   ; COPR: the end command at 0x20
        extu.w  r0,r11
        sleep

vbi:    mov.l   p_vdp1,r1
        mov     #2,r0
        mov.w   r0,@(2,r1)
        mov.l   p_box,r1
        mov.l   @r1,r0
        add     #1,r0
        rts
        mov.l   r0,@r1

vbo:    mov.l   p_vdp1,r1
        mov     #3,r0
        rts
        mov.w   r0,@(2,r1)

        .align  4
p_box:      .long 0x06000700
p_vram:     .long 0x25C00000
p_vdp1:     .long 0x25D00000
p_setuint:  .long 0x06000300
p_chgscuim: .long 0x06000344
p_vbi:      .long vbi
p_vbo:      .long vbo
k_local:    .long 0x000A0000
k_end:      .long 0x80000000
