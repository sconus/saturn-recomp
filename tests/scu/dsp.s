; TEST SCU DSP from a program: the program loaded through PPAF/PPD and its data through PDA/PDD, a sum of four words in an LPS loop, the result sent to work RAM by the DSP's DMA, a JMP T0 wait, ENDI's interrupt, the E flag in PPAF cleared by reading it, the result read back through PDD
; ENTRY h_dsp
; EXPECT r9=1 r2=0x00040000 r3=0 r4=100 r5=0
; EXPECT mem32[0x06000700]=100 mem32[0x06000704]=0
        .base   0x06004000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_ppaf,r12      ; PPAF, then PPD +4, PDA +8, PDD +12, IMS +32, IST +36
        mov.w   v_ims,r0
        mov.l   r0,@(32,r12)    ; IMS: the DSP end only
        mov     #0,r9
        mov     #0,r0
        ldc     r0,sr
        ; the program, from address 0
        mov.l   v_le,r0
        mov.l   r0,@r12         ; PPAF: LE, PC 0
        mova    prog,r0
        mov     r0,r1
        mov     #11,r2
lp:     mov.l   @r1+,r0
        dt      r2
        bf/s    lp
        mov.l   r0,@(4,r12)     ; PPD
        ; the data: RAM0 = 10, 20, 30, 40
        mov     #0,r0
        mov.l   r0,@(8,r12)     ; PDA: RAM0 address 0
        mov     #10,r0
        mov.l   r0,@(12,r12)
        mov     #20,r0
        mov.l   r0,@(12,r12)
        mov     #30,r0
        mov.l   r0,@(12,r12)
        mov     #40,r0
        mov.l   r0,@(12,r12)
        ; start: PPAF EX
        mov     #1,r0
        shll16  r0
        mov.l   r0,@r12
w1:     mov     r9,r0
        cmp/eq  #1,r0
        bf      w1
        mov.l   @r12,r2         ; PPAF: E (bit 18), stopped, PC past ENDI
        mov     #-1,r0
        shll16  r0
        shll2   r0
        and     r0,r2           ; the flag bits only (S Z C V E EX)
        mov.l   @r12,r3
        and     r0,r3           ; read again: E cleared
        mov     #0x40,r0
        mov.l   r0,@(8,r12)     ; PDA: RAM1 address 0
        mov.l   @(12,r12),r4    ; the sum
        mov.l   @(12,r12),r5    ; RAM1[1], never written
        mov.w   v_none,r0
        mov.l   r0,@(32,r12)    ; IMS: all masked, so the program can end
        mov     #-16,r0
        ldc     r0,sr
        sleep

h_dsp:  mov.l   r0,@-r15
        add     #1,r9
        mov     #-33,r0
        mov.l   r0,@(36,r12)    ; IST: clear the DSP end
        mov.l   @r15+,r0
        rte
        nop
v_ims:  .word   0xBFDF
v_none: .word   0xBFFF
        .align  4
v_le:   .long   0x8000
p_icr:  .long   0xFFFFFEE0
p_ppaf: .long   0x25FE0080
; the DSP program
prog:   .long   0x9D8001C0      ;  0 MVI #0x06000700/4,WA0
        .long   0x00001A03      ;  1 MOV #3,LOP
        .long   0x01C20000      ;  2 MOV MC0,P  CLR A
        .long   0xE8000000      ;  3 LPS
        .long   0x19C40000      ;  4 AD2  MOV MC0,P  MOV ALU,A  (4 times)
        .long   0x00003109      ;  5 MOV ALL,MC1
        .long   0x00001D00      ;  6 MOV #0,CT1
        .long   0xC0009101      ;  7 DMA M1,D0,1
        .long   0xD3400008      ;  8 JMP T0,8
        .long   0x00000000      ;  9 NOP
        .long   0xF8000000      ; 10 ENDI
vectors:
        .space  0x45*4
        .long   h_dsp
