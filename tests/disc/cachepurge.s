; TEST recompiled code and the SH-2 cache (plans/14): code rewritten through the cache-through area keeps running as the cache holds it, and runs new after the cache line is purged, recompiled as interpreted
; DISC
; RECOMP changed=1 fallback=8
; EXPECT r8=1 r9=1 r10=2
        .base   0x06004000
start:  mov.l   p_ccr,r1
        mov     #1,r0
        mov.b   r0,@r1          ; cache on
        mov.l   p_func,r3
        mov.l   @r3,r3          ; a read fills func's line (our instruction fetches do not fill)
        bsr     func
        nop
        mov     r0,r8           ; 1
        mov.l   p_ct,r2
        mov.w   new_op,r0
        mov.w   r0,@r2          ; "mov #2,r0" in RAM, not in the cache
        bsr     func
        nop
        mov     r0,r9           ; still 1: the cache has the old line
        mov.l   p_purge,r2
        mov     #0,r0
        mov.l   r0,@r2          ; purge that line
        bsr     func
        nop
        mov     r0,r10          ; 2
        mov     #-16,r0
        ldc     r0,sr
        sleep
        nop
        .align  4
func:   rts
fslot:  mov     #1,r0
new_op: .word   0xE002
        .align  4
p_ccr:  .long   0xFFFFFE92
p_func: .long   func
p_ct:   .long   fslot + 0x20000000
p_purge: .long  func + 0x40000000     ; a long write: the line, 4-byte aligned
