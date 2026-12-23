import sys; import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vgen import *
t=T()
R,G,B,W="F80000","00F800","0000F8","F8F8F8"
main = r"""done:   mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_scu,r12
        mov.l   v_ims,r0
        mov.l   r0,@r12         ; IMS: V-blank IN and H-blank IN
        mov     #0,r8
        mov     #0,r10
        mov     #0,r11
        mov.l   p_log,r13
        mov     #0,r0
        ldc     r0,sr
loop:   sleep
        mov     r10,r0
        cmp/eq  #5,r0           ; five frames
        bf      loop
        mov.l   v_none,r0
        mov.l   r0,@r12         ; IMS: all masked, so the program can end
        mov     #-16,r0
        ldc     r0,sr
        sleep

; V-blank IN: count the frame, log the H-blanks of the frame just finished,
; TVSTAT and the latched line counter, then scroll NBG0 8 dots further.
h_vbin: mov.l   r0,@-r15
        mov.l   r1,@-r15
        add     #1,r10
        mov     r11,r8
        mov     #0,r11
        mov.l   r8,@r13
        mov.l   p_vdp2,r1
        mov.w   @(4,r1),r0      ; TVSTAT
        mov.w   r0,@(4,r13)
        mov.w   @(2,r1),r0      ; EXTEN: reading it latches HCNT and VCNT
        mov.w   @(10,r1),r0     ; VCNT
        mov.w   r0,@(6,r13)
        add     #8,r13
        mov     r10,r0
        shll2   r0
        add     r0,r0
        mov.l   p_scx,r1
        mov.w   r0,@r1          ; NBG0 X scroll = 8 x frames
        mov     #-2,r0
        mov.l   r0,@(4,r12)     ; IST: clear V-blank IN
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop
h_hbin: add     #1,r11
        rte
        nop
        .align  4
p_icr:  .long   0xFFFFFEE0
p_scu:  .long   0x25FE00A0
v_ims:  .long   0xBFFA
v_none: .long   0xBFFF
p_log:  .long   0x26000600
p_vdp2: .long   0x25F80000
p_scx:  .long   0x25F80070
vectors:
        .space  0x40*4
        .long   h_vbin
        .long   0
        .long   h_hbin
        .space  0x3C*4"""
t.head("""; TEST the real display timing drives interrupts: a V-blank IN handler runs for five frames,
; logs the H-blanks counted in each frame (263 lines, so 263 for every whole frame), TVSTAT
; (VBLANK and ODD set) and the line counter latched by reading EXTEN (line 224), and scrolls
; NBG0 8 dots more each frame. The picture is the one after the fifth frame: X scroll 40.
; NBG0 map: cell (cx, cy) shows colour ((cx + cy) mod 4): red, green, blue, white.
; VDP2
; ENTRY h_vbin
; ENTRY h_hbin
; EXPECT r10=5 r8=263
; EXPECT mem32[0x06000608]=263 mem16[0x0600060C]=0x000A mem16[0x0600060E]=224
; EXPECT mem32[0x06000610]=263 mem32[0x06000618]=263 mem32[0x06000620]=263
; EXPECT mem16[0x06000604]=0x000A mem16[0x06000606]=224 mem16[0x06000624]=0x000A mem16[0x06000626]=224""",
       [(0,0,G),(3,0,G),(8,0,B),(0,8,B),(319,223,W),(312,0,R)])
t.out = [l.replace("done:   sleep", main) for l in t.out]
t.raw(open(S+"/solid.txt").read())
m=[1+((cx+cy)%4) for cy in range(64) for cx in range(64)]
t.words(0x25E04000, m, "NBG0 page (1-word names) at 0x4000")
t.words(0x25F00000, [0x0000,0x001F,0x03E0,0x7C00,0x7FFF], "colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white")
t.raw("""        .long   0x25F80020, 1           ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80030, 1           ; PNCN0: 1-word names
        .word   0x8000
        .align  4
        .long   0x25F80040, 2           ; maps: NBG0 page 2
        .word   0x0202, 0x0202
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG0 1
        .word   0x0001
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4""")
t.end()
