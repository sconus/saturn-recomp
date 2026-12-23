; TEST the backup library (plans/14): BUP_Init formats the internal backup RAM and lists it; Stat, Write, Write again without overwriting, Dir, Read, Verify, Delete, and the dates
; DISC
; EXPECT r1=0x01FE r2=0 r3=169 r4=0 r7=0 r8=0 r9=5 r10=0x0178A63A r11=7 r12=0x01FB r13=0x01FE
; EXPECT mem8[0x00180001]=0x42 mem8[0x00180003]=0x61 mem32[0x06030000]=0x00010203 mem32[0x06030060]=0x60616263
; EXPECT mem32[0x06031000]=0x00010001 mem32[0x06031004]=0 mem32[0x06031008]=0
; EXPECT mem32[0x06032000]=0x54455354 mem32[0x0603201C]=100 mem32[0x06032020]=0x00030000
; EXPECT mem32[0x06033000]=0x2E0C0611 mem32[0x06033004]=0x1E000000 mem32[0x06030064]=0 mem32[0x06035000]=6 mem32[0x06035004]=1
; EXPECT mem32[0x06035008]=0x06024000 mem32[0x0603500C]=0
        .base   0x06004000
start:  mov.l   p_init,r0       ; BUP_Init(lib, work, config)
        mov.l   @r0,r0
        mov.l   a_lib,r4
        mov.l   a_work,r5
        mov.l   a_cfg,r6
        jsr     @r0
        nop
        mov.l   p_lib,r0
        mov.l   @r0,r14         ; the library's table: in the work room (plans/23)
        mov.l   a_res,r4
        mov.l   r14,@(8,r4)
        mov.l   @(28,r14),r0    ; BUP_Dir of a cartridge that is not there: no files
        mov     #1,r4
        mov.l   a_pat,r5
        mov     #4,r6
        mov.l   a_out,r7
        jsr     @r0
        nop
        mov.l   a_res,r4
        mov.l   r0,@(12,r4)
        mov.l   @(12,r14),r0    ; BUP_Stat(0, 100, stat)
        mov     #0,r4
        mov     #100,r5
        mov.l   a_stat,r6
        jsr     @r0
        nop
        mov.l   a_stat,r1
        mov.l   @(16,r1),r1     ; free blocks: 510
        mov.l   @(16,r14),r0    ; BUP_Write(0, dir, data, 0)
        mov     #0,r4
        mov.l   a_dir,r5
        mov.l   a_data,r6
        jsr     @r0
        mov     #0,r7
        mov     r0,r2
        mov.l   @(12,r14),r0    ; BUP_Stat again: 507 free, 169 such files fit
        mov     #0,r4
        mov     #100,r5
        mov.l   a_stat,r6
        jsr     @r0
        nop
        mov.l   a_stat,r3
        mov.l   @(16,r3),r12
        mov.l   @(20,r3),r3
        mov.l   @(16,r14),r0    ; BUP_Write without overwriting: 6
        mov     #0,r4
        mov.l   a_dir,r5
        mov.l   a_data,r6
        jsr     @r0
        mov     #1,r7
        mov.l   a_res,r4        ; results kept in RAM: r5..r7 are arguments
        mov.l   r0,@r4
        mov.l   @(28,r14),r0    ; BUP_Dir(0, "TEST", 4, out): 1 file
        mov     #0,r4
        mov.l   a_pat,r5
        mov     #4,r6
        mov.l   a_out,r7
        jsr     @r0
        nop
        mov.l   a_res,r4
        mov.l   r0,@(4,r4)
        mov.l   @(20,r14),r0    ; BUP_Read(0, "TESTFILE", buf)
        mov     #0,r4
        mov.l   a_dir,r5
        mov.l   a_buf,r6
        jsr     @r0
        nop
        mov     r0,r7
        mov.l   @(32,r14),r0    ; BUP_Verify(0, "TESTFILE", data): 0
        mov     #0,r4
        mov.l   a_dir,r5
        mov.l   a_data,r6
        jsr     @r0
        nop
        mov     r0,r8
        mov.l   @(32,r14),r0    ; BUP_Verify against other bytes: 7
        mov     #0,r4
        mov.l   a_dir,r5
        mov.l   a_dir,r6
        jsr     @r0
        nop
        mov     r0,r11
        mov.l   @(24,r14),r0    ; BUP_Delete(0, "TESTFILE")
        mov     #0,r4
        mov.l   a_dir,r5
        jsr     @r0
        nop
        mov.l   @(20,r14),r0    ; BUP_Read now: 5
        mov     #0,r4
        mov.l   a_dir,r5
        mov.l   a_buf2,r6
        jsr     @r0
        nop
        mov     r0,r9
        mov.l   @(12,r14),r0    ; all 510 blocks free again
        mov     #0,r4
        mov     #100,r5
        mov.l   a_stat,r6
        jsr     @r0
        nop
        mov.l   a_stat,r13
        mov.l   @(16,r13),r13
        mov.l   @(40,r14),r0    ; BUP_SetDate(2026-12-06 17:30)
        mov.l   a_date,r4
        jsr     @r0
        nop
        mov     r0,r10
        mov.l   @(36,r14),r0    ; BUP_GetDate(that, out)
        mov     r10,r4
        mov.l   a_dout,r5
        jsr     @r0
        nop
        mov     #0,r4
        mov     #-16,r0
        ldc     r0,sr
        sleep
        .align  4
p_init: .long 0x06000358
p_lib:  .long 0x06000354
a_lib:  .long 0x06020000
a_work: .long 0x06024000
a_cfg:  .long 0x06031000
a_stat: .long 0x06031100
a_out:  .long 0x06032000
a_buf:  .long 0x06030000
a_buf2: .long 0x06034000
a_dout: .long 0x06033000
a_res:  .long 0x06035000
a_dir:  .long dir
a_data: .long data
a_pat:  .long pat
a_date: .long date
dir:    .byte 0x54,0x45,0x53,0x54,0x46,0x49,0x4C,0x45,0,0,0,0     ; "TESTFILE"
        .byte 0x43,0x4F,0x4D,0x4D,0x45,0x4E,0x54,0,0,0,0          ; "COMMENT"
        .byte 1                                                    ; language
        .long 0x0178A63A                                           ; date
        .long 100                                                  ; data size
        .word 0, 0
pat:    .byte 0x54,0x45,0x53,0x54,0,0,0,0,0,0,0,0                 ; "TEST"
date:   .byte 46,12,6,17,30,0,0,0
        .align  4
data:   .long 0x00010203, 0x04050607, 0x08090A0B, 0x0C0D0E0F, 0x10111213, 0x14151617
        .long 0x18191A1B, 0x1C1D1E1F, 0x20212223, 0x24252627, 0x28292A2B, 0x2C2D2E2F
        .long 0x30313233, 0x34353637, 0x38393A3B, 0x3C3D3E3F, 0x40414243, 0x44454647
        .long 0x48494A4B, 0x4C4D4E4F, 0x50515253, 0x54555657, 0x58595A5B, 0x5C5D5E5F
        .long 0x60616263
