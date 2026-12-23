#!/usr/bin/env bash
# Proves the checks: for each deliberate break, copy the tree to a scratch
# folder, change one thing, run scripts/check.sh there and count the real
# FAIL lines. Every break must produce at least one. The real tree is never
# touched (no git checkout involved).
#
#   scripts/breaks.sh              all breaks
#   scripts/breaks.sh NAME...      only the named breaks
#   SCRATCH=/some/dir scripts/breaks.sh
set -u
cd "$(dirname "$0")/.."
ROOT=$(pwd)
SCRATCH=${SCRATCH:-$(mktemp -d)}
mkdir -p "$SCRATCH"
ONLY=" $* "
caught=0; missed=0; broken=0

# brk NAME FILE OLD NEW: replace the first OLD with NEW (NEW may be empty).
# FILE "-" with OLD = a path means: delete that file.
# FILE "!" with OLD = a shell command means: run it in the scratch copy.
brk() {
    local name=$1 file=$2 old=$3 new=$4
    if [ "$ONLY" != "  " ] && [[ "$ONLY" != *" $name "* ]]; then return; fi
    local dir="$SCRATCH/$name"
    rm -rf "$dir"
    mkdir -p "$dir"
    rsync -a --exclude build --exclude .git "$ROOT/" "$dir/"
    if [ "$file" = "-" ]; then
        rm "$dir/$old" || { printf 'STALE   %-28s (file not found)\n' "$name"; broken=$((broken+1)); return; }
    elif [ "$file" = "!" ]; then
        (cd "$dir" && bash -c "$old") || { printf 'STALE   %-28s (command failed)\n' "$name"; broken=$((broken+1)); return; }
    elif ! python3 -I - "$dir/$file" "$old" "$new" <<'PY'
import sys
path, old, new = sys.argv[1], sys.argv[2], sys.argv[3]
s = open(path).read()
if old not in s:
    sys.exit(1)
open(path, "w").write(s.replace(old, new, 1))
PY
    then
        printf 'STALE   %-28s (text not found in %s)\n' "$name" "$file"; broken=$((broken+1)); return
    fi
    local fails
    fails=$("$dir/scripts/check.sh" 2>&1 | grep -c '^FAIL')
    if [ "$fails" -gt 0 ]; then
        printf 'caught  %-28s %4d FAIL lines\n' "$name" "$fails"; caught=$((caught+1))
    else
        printf 'MISSED  %-28s    0 FAIL lines\n' "$name"; missed=$((missed+1))
    fi
}

# ---- step 1: interpreter, table, assembler, test runner ----
brk addc-no-carry      runtime/sh2/sh2.c   'R[n] = tmp1 + T;' 'R[n] = tmp1;'
brk div1-q-wrong       runtime/sh2/sh2.c   'q = q ? (tmp1 == 0) : tmp1;' 'q = q ? tmp1 : (tmp1 == 0);'
brk table-swapw-negc   runtime/sh2/sh2_isa.c '"0110nnnnmmmm1001"' '"0110nnnnmmmm1010"'
brk table-shlr16-bits  runtime/sh2/sh2_isa.c '"0100nnnn00101001"' '"0100nnnn00111001"'
brk asm-branch-off1    tools/sh2asm/sh2asm.c 'd = (target - (int64_t)(pc + 4)) / 2;' 'd = (target - (int64_t)(pc + 4)) / 2 + 1;'
brk asm-movl-pc-round  tools/sh2asm/sh2asm.c 'base = (int64_t)((pc + 4) & ~3u);' 'base = (int64_t)pc + 4;'
brk slot-skipped       runtime/sh2/sh2.c   'if (exec(c, sin, sop, spc)) {' 'if (0 && exec(c, sin, sop, spc)) {'
brk movl-no-fault      runtime/sh2/sh2.c   'case OP_MOVL_L:  ALIGNED(R[m], 4);' 'case OP_MOVL_L:'
brk macw-no-mach-bit   runtime/sh2/sh2.c   'c->macl = 0x7FFFFFFFu; c->mach |= 1;' 'c->macl = 0x7FFFFFFFu;'
brk bt-taken-cycles    runtime/sh2/sh2_isa.c '"10001001dddddddd", 1, 3,' '"10001001dddddddd", 1, 2,'
brk movw-zero-extend   runtime/sh2/sh2.c   'R[n] = sx16(RD16(R[m]));' 'R[n] = RD16(R[m]);'
brk rte-swapped        runtime/sh2/sh2.c   'target = RD32(R[15]); R[15] += 4;
        c->sr = RD32(R[15]) & SR_MASK;' 'c->sr = RD32(R[15]) & SR_MASK; R[15] += 4;
        target = RD32(R[15]);'
brk test-file-removed  -                   tests/sh2/negc.s ''
brk wrong-expectation  tests/sh2/add.s     'r1=0xB0' 'r1=0xB1'
brk never-sleeps       tests/sh2/loops.s   '        nop
        sleep' '        bra     start
        nop'
brk compiler-warning   runtime/sh2/sh2.c   'uint32_t *sh2_coverage;' 'uint32_t *sh2_coverage; static int unused_break;'

# ---- step 2: recompiler, runtime, differential harness ----
brk rc-addc-no-carry   recomp/sh2recomp.c  '(uint64_t)c->r[%d] + c->r[%d] + T_;' '(uint64_t)c->r[%d] + c->r[%d];'
brk rc-bts-after-slot  recomp/sh2recomp.c  'o("    if (take) {\n");' 'o("    if (%sT_) {\n", in->op == OP_BTS ? "" : "!");'
brk rc-pr-after-slot   recomp/sh2recomp.c  '            if (in->flags & SH2F_CALL) o("    c->pr = 0x%08xu;\n", a + 4);
            if (in->op == OP_RTE)
                o("    tg = RD32(c->r[15]); c->r[15] += 4; c->sr = RD32(c->r[15]) & 0x3F3u; c->r[15] += 4;\n");
            o("    RC_IFETCH(0x%08xu);\n", s);
            emit_body(sin, sop, s);' '            if (in->op == OP_RTE)
                o("    tg = RD32(c->r[15]); c->r[15] += 4; c->sr = RD32(c->r[15]) & 0x3F3u; c->r[15] += 4;\n");
            o("    RC_IFETCH(0x%08xu);\n", s);
            emit_body(sin, sop, s);
            if (in->flags & SH2F_CALL) o("    c->pr = 0x%08xu;\n", a + 4);'
brk rc-taken-cycles    recomp/sh2recomp.c  'o("        c->cycles += %d;\n", in->taken);' 'o("        c->cycles += %d;\n", in->taken - 1);'
brk rc-slot-pcrel      recomp/sh2recomp.c  'emit_body(sin, sop, s);' 'emit_body(sin, sop, a);'
brk rc-no-jump-tables  recomp/sh2recomp.c  'else if (t.have_mova) scan_table(t.mova, 0, 0);' 'else if (0) scan_table(t.mova, 0, 0);'
brk rc-no-braf-tables  recomp/sh2recomp.c  'else if (t.have_mova) scan_table(t.mova, 1, a + 4);' 'else if (0) scan_table(t.mova, 1, a + 4);'
brk rc-no-const-track  recomp/sh2recomp.c  'if (known) { add_entry(rv); stat_resolved++; }' 'if (0) { add_entry(rv); stat_resolved++; }'
brk rc-no-fault-check  recomp/sh2recomp.c  'case OP_MOVW_L: case OP_MOVL_L: case OP_MOVW_P: case OP_MOVL_P:' 'case OP_MOVW_L: case OP_MOVL_L: case OP_MOVW_P:'
brk rc-div1-q          runtime/recomp/rc_runtime.h 'q = top ^ carry ^ mm;' 'q = top ^ carry;'
brk rc-macw-no-mach    runtime/recomp/rc_runtime.h 'c->mach |= 1u;' ''
brk rc-rte-no-mask     recomp/sh2recomp.c  'c->sr = RD32(c->r[15]) & 0x3F3u; c->r[15] += 4;\n");' 'c->sr = RD32(c->r[15]); c->r[15] += 4;\n");'
brk rc-negc-borrow     recomp/sh2recomp.c  'uint64_t r = 0ull - c->r[%d] - T_;' 'uint64_t r = 0ull - c->r[%d];'
brk rc-postinc-same    recomp/sh2recomp.c  'if (n == m) o("    { uint32_t a = c->r[%d]; c->r[%d] = %s; }\n", m, n, r);' 'if (n == m) o("    { uint32_t a = c->r[%d]; c->r[%d] = %s; c->r[%d] += %du; }\n", m, n, r, m, in->size);'
brk rt-lookup-off1     runtime/recomp/rc_runtime.c 'if (rc_blocks[mid].addr < pc) lo = mid + 1;' 'if (rc_blocks[mid].addr <= pc) lo = mid + 1;'
brk rt-replay-ignored  runtime/recomp/rc_runtime.c 'sh2_step(c);
            st->replays++;' 'st->replays++;'
brk harness-no-memory  tests/harness/difftest.c 'for (uint32_t i = 0; i < TEST_RAM_SIZE; i++)' 'for (uint32_t i = 0; i < 0; i++)'
brk harness-no-cycles  tests/harness/difftest.c 'DIFF("cycles", a->cycles, b->cycles);' ''
brk harness-no-misses  tests/harness/difftest.c 'return (int)nmisses <= allowed;' 'return 1;'
brk rc-sees-hidden-code tests/recomp/computed_jump.s 'RECOMP fallback=2' 'RECOMP fallback=1'

# ---- step 3: two CPUs, event points, on-chip modules ----
brk frt-clear-to-one   runtime/sh2/sh2_onchip.c 'v == f->ocra) { f->frc = 0; wrap = 1; }' 'v == f->ocra) { f->frc = 1; wrap = 1; }'
brk frt-period-skip    runtime/sh2/sh2_onchip.c 'used += left - left % period;' 'used += left - left % period + (left > period);'
brk frt-next-early     runtime/sh2/sh2_onchip.c 'return (s->frt_time / div + used) * div;' 'return (s->frt_time / div + used - 1) * div;'
brk frt-no-temp-latch  runtime/sh2/sh2_onchip.c 'case 0x12: s->temp = (uint8_t)s->frc; return' 'case 0x12: return'
brk divu-rem-sign            runtime/sh2/sh2_onchip.c 'return div_end(s, (uint32_t)(n / d), (uint32_t)(n % d), DIV_CYCLES);' 'return div_end(s, (uint32_t)(n / d), (uint32_t)(n % d < 0 ? -(n % d) : n % d), DIV_CYCLES);'
brk divu-no-ovf              runtime/sh2/sh2_onchip.c '    s->dvcr |= DV_OVF;
    return div_end' '    return div_end'
brk dma-dec-is-inc     runtime/sh2/sh2_onchip.c 'else if (dm == 2) s->dma[i].dar -= sz;' 'else if (dm == 2) s->dma[i].dar += sz;'
brk dma-cost           runtime/sh2/sh2_onchip.c 'return dma_unit(chcr) == 16 ? 8 : 2;' 'return dma_unit(chcr) == 16 ? 8 : 1;'
brk dma-te-sticky            runtime/sh2/sh2_onchip.c '(s->dma[i].chcr & (v | (s->te_new >> i & 1u) << 1) & CH_TE)' '(s->dma[i].chcr & CH_TE)'
brk wdt-any-key        runtime/sh2/sh2_onchip.c '        if (key == 0xA5) {
            s->wtcsr' '        if (key == 0xA5 || key == 0x55) {
            s->wtcsr'
brk wdt-div            runtime/sh2/sh2_onchip.c '{ 2, 64, 128, 256,' '{ 4, 64, 128, 256,'
brk bsc-no-key         runtime/sh2/sh2_onchip.c 'if ((v >> 16) != 0xA55Au) return;' 'if (0) return;'
brk cache-no-purge     runtime/sh2/sh2_onchip.c 'if (s->tag[e][w] == tag) s->valid[e][w] = 0;' 'if (s->tag[e][w] == tag) { }'
brk cache-lru-way1     runtime/sh2/sh2_onchip.c 'case 1:  l = (uint8_t)((l | 0x20) & ~0x06); break;' 'case 1:  l = (uint8_t)((l | 0x20) & ~0x02); break;'
brk cache-tw-all-ways  runtime/sh2/sh2_onchip.c 'if (s->ccr & CCR_TW) return (l & 0x01) ? 2 : 3;' 'if (s->ccr & CCR_TW) return (l & 0x01) ? 0 : 3;'
brk cache-through-cached runtime/sh2/sh2_onchip.c '    switch (a >> 29) {
    case 0:
        if (ch->st.ccr & CCR_CE) return cached_read' '    switch ((a >> 29) & 6) {
    case 0:
        if (ch->st.ccr & CCR_CE) return cached_read'
brk cache-fetch-fills  runtime/sh2/sh2_onchip.c '            int w = cache_find(&ch->st, a);
            if (w >= 0)' '            return (uint16_t)cached_read(ch, a, 2);
            int w = cache_find(&ch->st, a);
            if (w >= 0)'
brk intc-tie-last-wins runtime/sh2/sh2_onchip.c 'if ((active) && l_ > best)' 'if ((active) && l_ >= best && l_)'
brk icap-wrong-cpu     runtime/sh2/dualsh2.c '{ sh2chip_input_capture(&d->chip[1]); return 1; }' '{ sh2chip_input_capture(&d->chip[0]); return 1; }'
brk sched-no-quantum   runtime/sh2/dualsh2.c 'if (other != SH2_NEVER && other + d->quantum < bound)' 'if (0)'
brk irq-mask-compare   runtime/sh2/sh2.c 'if (c->irq_level > ((c->sr & SR_IMASK) >> 4)) {' 'if (c->irq_level >= ((c->sr & SR_IMASK) >> 4) && c->irq_level) {'
brk irq-saves-next-pc  runtime/sh2/sh2.c 'R[15] -= 4; WR32(R[15] & ~3u, c->pc);' 'R[15] -= 4; WR32(R[15] & ~3u, c->pc + 2);'
brk ev-not-after-bt    runtime/sh2/sh2.c 'c->pc = sh2_branch_target(in, op, pc); c->ev = 1; }' 'c->pc = sh2_branch_target(in, op, pc); }'
brk rc-irq-compare     runtime/recomp/rc_runtime.h 'c->irq_level > ((c->sr >> 4) & 15u)) JUMP_TO(pc_)' 'c->irq_level > ((c->sr >> 4) & 15u) + 1) JUMP_TO(pc_)'
brk rc-no-mem-check    recomp/sh2recomp.c 'if (is_event_insn(a)) o("    EVENT_CHECK' 'if (0 && is_event_insn(a)) o("    EVENT_CHECK'
brk rc-no-taken-check  recomp/sh2recomp.c 'if (taken) o("%sEVENT_CHECK' 'if (0) o("%sEVENT_CHECK'
brk rc-jump-no-event   runtime/recomp/rc_runtime.h 'c->pc = (pc_); c->ev = 1; return;' 'c->pc = (pc_); return;'
brk rc-bsr-no-event    recomp/sh2recomp.c 'case OP_BSR: o("    JUMP_TO(' 'case OP_BSR: o("    EXIT_TO('
brk rc-no-resume-entry recomp/sh2recomp.c 'ents[nents].addr = a; ents[nents].func = blocks[lo - 1].func; nents++; nresume++;' 'nresume++;'
brk harness-no-slave   tests/harness/dualtest.c 'for (int k = 0; k < 2; k++) {
        const char *who' 'for (int k = 0; k < 1; k++) {
        const char *who'
brk harness-no-periph  tests/harness/dualtest.c 'for (size_t i = 0; i < sizeof(SH2OnChip); i++)' 'for (size_t i = 0; i < 0; i++)'
brk twocpu-expectation tests/twocpu/spinlock.s 'EXPECT r9=200' 'EXPECT r9=199'

# ---- step 4: Saturn memory map, SMPC, SCU routing ----
brk asm-base-ignored   tools/sh2asm/sh2asm.c 'else c->pc = c->base = (uint32_t)v;' 'else c->pc = (uint32_t)v;'
brk rc-base-not-passed tests/harness/sh2test.c 'if (t.asmout.base) printf("-b 0x%08x ", t.asmout.base);' ''
brk lwram-mirror-mask  runtime/saturn/saturn.c 'SAT_RAM,   st->lwram, 0xFFFFFu);' 'SAT_RAM,   st->lwram, 0x7FFFFu);'
brk backup-mirror-mask runtime/saturn/saturn.c 'SAT_ODD,   st->backup, 0xFFFFu);' 'SAT_ODD,   st->backup, 0x7FFFu);'
brk ram-wr32-halves    runtime/saturn/saturn.c 'CODE_WRITE(s, p, a, 4); put32(p->mem + (a & p->mask), v); return;' 'CODE_WRITE(s, p, a, 4); put32(p->mem + (a & p->mask), (v << 16) | (v >> 16)); return;'
brk backup-even-kept   runtime/saturn/saturn.c 'case SAT_ODD:  if (a & 1) p->mem' 'case SAT_ODD:  if (1) p->mem'
brk w16-byte-accepted        runtime/saturn/saturn.c 'case SAT_W16: case SAT_VDP2: case SAT_VDP1: case SAT_CD: s->st.bad_width_writes++; return;' 'case SAT_VDP2: p->mem[a & p->mask] = v; return;
    case SAT_W16: case SAT_VDP1: case SAT_CD: s->st.bad_width_writes++; return;'
brk w16-split-order    runtime/saturn/saturn.c 'wr16(x, a, (uint16_t)(v >> 16)); wr16(x, a + 2, (uint16_t)v); return;' 'wr16(x, a + 2, (uint16_t)(v >> 16)); wr16(x, a, (uint16_t)v); return;'
brk minit-wrong-cpu    runtime/saturn/saturn.c 'p->kind == SAT_MINIT ? 1 : 0' 'p->kind == SAT_MINIT ? 0 : 1'
brk fetch-counts       runtime/saturn/saturn.c '    s->bus.fetch16 = fetch16;' '    s->bus.fetch16 = NULL;'
brk sshon-no-reset     runtime/saturn/saturn.c '    sh2chip_reset(sl, &s->d.ext, 1);' ''
brk events-not-lowered runtime/saturn/saturn.c 'if (e < m->sched_limit) {' 'if (0) {'
brk blank-vbout-late   runtime/saturn/saturn.c 'if (++b->line >= b->lines)' 'if (++b->line > b->lines)'
brk master-past-events runtime/sh2/dualsh2.c 'if (x == 0) { uint64_t e = mnext(d, 0); if (e < bound) bound = e; }' ''
brk done-ignores-mach        runtime/sh2/dualsh2.c '(i == 1 ? ch->st.irl_max <= imask(&ch->cpu) : mnext(d, imask(&ch->cpu) + 1) == SH2_NEVER);' '1;'
brk irl-ack-not-called runtime/sh2/sh2_onchip.c 'if (ch->st.irl && c->irq_level == ch->st.irl && ch->irl_ack)' 'if (0)'
brk smpc-instant             runtime/saturn/smpc.c '    else s->done_at = t + cmd_cycles(s);' '    else s->done_at = t + 1;'
brk smpc-sf-stuck      runtime/saturn/smpc.c '    s->sf = 0;
    s->done_at = SMPC_NEVER;' '    s->done_at = SMPC_NEVER;'
brk smpc-busy-restart        runtime/saturn/smpc.c 'if (s->busy) { s->queued = 1; return; }' ''
brk intback-no-cont    runtime/saturn/smpc.c 'else if (v & 0x80) {' 'else if (0) {'
brk intback-pad-high   runtime/saturn/smpc.c 'uint16_t data = (uint16_t)(~s->pad[p]) | 0x0007u;' 'uint16_t data = (uint16_t)(s->pad[p]) | 0x0007u;'
brk intback-no-irq     runtime/saturn/smpc.c '            s->sr = (uint8_t)(0x80 | 0x40 | modes);
            act |= SMPC_ACT_IRQ;' '            s->sr = (uint8_t)(0x80 | 0x40 | modes);'
brk clock-no-century   runtime/saturn/smpc.c 'yoe * 365 + yoe / 4 - yoe / 100 + doy;' 'yoe * 365 + yoe / 4 + doy;'
brk clock-weekday      runtime/saturn/smpc.c '*wday = (int)((days + 1) % 7);' '*wday = (int)((days + 2) % 7);'
brk scu-tie-last-wins  runtime/saturn/scu.c 'level_tab[b] > bl)' 'level_tab[b] >= bl && level_tab[b])'
brk scu-level-table    runtime/saturn/scu.c '15, 14, 13, 12,' '13, 14, 15, 12,'
brk scu-ims-ignored    runtime/saturn/scu.c 'uint32_t p = s->ist & ~s->acked & ~mask_bits(s);' 'uint32_t p = s->ist & ~s->acked;'
brk scu-abus-unmasked  runtime/saturn/scu.c 'int abus_off = (s->ims & 0x8000u) || !(s->aiack & 1u);' 'int abus_off = !(s->aiack & 1u);'
brk scu-ist-write-sets runtime/saturn/scu.c 's->ist &= v | ~mask;' 's->ist |= v & mask;'
brk scu-ack-noop       runtime/saturn/scu.c '    s->acked |= 1u << b;
    if (b >= 16)' '    if (b >= 16)'
brk scu-raise-no-rearm runtime/saturn/scu.c '    s->acked &= ~(1u << bit);' ''
brk harness-no-satstate tests/harness/satcompare.c 'for (size_t i = 0; i < sizeof(SaturnState); i++)' 'for (size_t i = 0; i < 0; i++)'
brk harness-no-satslave tests/harness/satcompare.c 'for (int k = 0; k < 2; k++) {
        const char *who' 'for (int k = 0; k < 1; k++) {
        const char *who'
brk saturn-expectation tests/saturn/sshon.s 'mem32[0x06000500]=2' 'mem32[0x06000500]=3'

# ---- step 5: discs, IP.BIN, HLE BIOS, run-time code checks ----
brk raw-sector-offset  runtime/disc/disc.c 'memcpy(buf, raw + (want == 2 ? 24 : 16), DISC_SECTOR);' 'memcpy(buf, raw + 24, DISC_SECTOR);'
brk cue-type-ignored   runtime/disc/disc.c 'uint32_t size = type_size(c->type);' 'uint32_t size = DISC_RAW;'
brk cue-pregap-ignored runtime/disc/disc.c 'if (is_gap) t->gap = sec;' 'if (is_gap) (void)sec;'
brk first-read-last    runtime/disc/disc.c '    *f = files[0];' '    *f = files[0]; { DiscFile all[16]; int m; if (!disc_root(d, all, 16, &m, err, errlen) && m) *f = all[m - 1]; }'
brk iso-no-dot-check   runtime/disc/disc.c '} else if (nlen != 1 || r[33] != (seen == 1 ? 0 : 1)) {' '} else if (0) {'
brk ip-size-off1       runtime/disc/ip.c 'ip->ip_size > 0x8000' 'ip->ip_size >= 0x8000'
brk ip-first-low-off   runtime/disc/ip.c 'hwram_addr(ip->first_addr, IP_LOAD_ADDR,' 'hwram_addr(ip->first_addr, IP_LOAD_ADDR - 4,'
brk default-stack-m    runtime/disc/ip.h '#define IP_DEFAULT_STACK_M 0x06002000u' '#define IP_DEFAULT_STACK_M 0x06001000u'
brk mkdisc-unsorted    tools/mkdisc/mkdisc_lib.c '    qsort(files, (size_t)nfiles, sizeof *files, cmp_name);' ''
brk boot-irqs-masked         runtime/hle/hle_bios.c '    m->sr = 0; ' '    m->sr = 0xF0; '
brk boot-cache-off           runtime/hle/hle_bios.c '    s->d.chip[0].st.ccr = 1; ' '    s->d.chip[0].st.ccr = 0; '
brk vdp1-change-at-vbout     runtime/saturn/saturn.c 'if (act & VDP2_ACT_VDP1_CHANGE) vdp1_field_change' 'if (act & VDP2_ACT_VBLANK_OUT) vdp1_field_change'
brk bios-mask-stale          runtime/hle/hle_bios.c '    WR32(HLE_V_SCUMASK, m);' '    WR32(CT(HLE_V_SCUMASK), m);'
brk hle-no-icr               runtime/hle/hle_bios.c '    WR16(0xFFFFFEE0u, slave ? 0x0000 : 0x0001);' ''
brk slave-entry-table  runtime/hle/hle_bios.c 'c->pc = RD32(CT(HLE_SLAVE_ENTRY));' 'c->pc = RD32(CT(HLE_VEC_SLAVE + 0x250));'
brk slave-stack-fixed  runtime/hle/hle_bios.c 'c->r[15] = RD32(CT(HLE_V_STACK_S));' 'c->r[15] = IP_DEFAULT_STACK_S;'
brk scu-r3-not-saved   runtime/hle/hle_bios.c 'for (int i = 0; i < 8; i++) push(c, c->r[i]);' 'for (int i = 0; i < 8; i++) push(c, i == 3 ? 0 : c->r[i]);'
brk scu-ist-kept       runtime/hle/hle_bios.c '        WR32(SCU_IST, ~bit);' ''
brk scu-sr-not-set     runtime/hle/hle_bios.c 'c->sr = (ipr >> 16) & SR_MASK;' 'c->sr = 0xF0;'
brk scu-ipr-mask-off   runtime/hle/hle_bios.c 'WR32(SCU_IMS, mask | (ipr & 0xFFFFu));' 'WR32(SCU_IMS, mask);'
brk scu-mask-not-back  runtime/hle/hle_bios.c '        WR32(SCU_IMS, mask);
        rte(c, HLE_CYC_SCU_OUT);' '        rte(c, HLE_CYC_SCU_OUT);'
brk setuint-wrong-slot runtime/hle/hle_bios.c 'WR32(HLE_UINT_TABLE + 4 * (n - 0x40), c->r[5] ?' 'WR32(HLE_UINT_TABLE + 4 * (n - 0x41), c->r[5] ?'
brk setsint-no-default       runtime/hle/hle_bios.c 'uint32_t v = c->r[5] ? c->r[5] : hle_default_vector(n, slave || to_slave);' 'uint32_t v = c->r[5];'
brk mask-var-not-kept  runtime/hle/hle_bios.c '    WR32(HLE_V_SCUMASK, m);' ''
brk tassem-always-ok   runtime/hle/hle_bios.c 'if (b & 0x80) c->r[0] = 0;' 'if (0) c->r[0] = 0;'
brk unsupported-silent runtime/hle/hle_bios.c '        WR32(CT(HLE_V_UNSUP), RD32(CT(HLE_V_UNSUP)) + 1);' ''
brk slave-reset-no-ev  runtime/saturn/saturn.c '    sl->cpu.ev = 1;     /* starting at the reset vector is a taken jump */' ''
brk trap-not-in-rcrun  runtime/recomp/rc_runtime.c '            if (sh2_trap(c)) { st->traps++; continue; }   /* host routine */' ''
brk hash-not-checked   runtime/recomp/rc_runtime.c 'if (e >= 0 && func_ok(c, st, rc_blocks[e].func)) {' 'if (e >= 0 && (func_ok(c, st, rc_blocks[e].func) || 1)) {'
brk rehash-never       runtime/recomp/rc_runtime.c 'if (!fs->checked[u] || fs->checked_gen[u] != gen) {' 'if (!fs->checked[u]) {'
brk wr16-no-code-write runtime/saturn/saturn.c 'case SAT_RAM: CODE_WRITE(s, p, a, 2); put16' 'case SAT_RAM: put16'
brk recomp-hash-wrong  recomp/sh2recomp.c 'for (uint32_t a = from; a < blocks[i].end; a++) h = (h ^ img[a - base]) * 16777619u;' 'for (uint32_t a = from; a + 2 < blocks[i].end; a++) h = (h ^ img[a - base]) * 16777619u;'
brk recomp-E-ignored   recomp/sh2recomp.c '                if (nentries < 65536) entries[nentries++] = (uint32_t)v;' '                (void)v;'
brk compare-skips-bios tests/harness/satcompare.c 'if (p[i] != q[i]) {' 'if (p[i] != q[i] && (i < offsetof(SaturnState, hwram) || i >= offsetof(SaturnState, hwram) + 0x1000)) {'
brk disc-expectation   tests/disc/boot.s 'mem32[0x06000E08]=0x06001000' 'mem32[0x06000E08]=0x06001004'

# ---- step 6: VDP2 timing, picture, rotation, window and pads ----
brk line-cycles-off1         runtime/saturn/vdp2.c 'v->line_cycles = dots * VDP2_CYCLES_PER_DOT;' 'v->line_cycles = dots * VDP2_CYCLES_PER_DOT + 1;'
brk hblank-in-late           runtime/saturn/vdp2.c 'v->hbl_at = shown_dots * VDP2_CYCLES_PER_DOT;' 'v->hbl_at = (shown_dots + 1) * VDP2_CYCLES_PER_DOT;'
brk vblank-in-late           runtime/saturn/vdp2.c 'if (v->line == v->shown) {' 'if (v->line == v->shown + 1u) {'
brk pal-lines-ignored        runtime/saturn/vdp2.c 'v->lines = (uint16_t)(v->pal ? VDP2_PAL_LINES : VDP2_NTSC_LINES);' 'v->lines = (uint16_t)VDP2_NTSC_LINES;'
brk vblank-flag-disp         runtime/saturn/vdp2.c 'int vbl = !disp || v->line >= v->shown;' 'int vbl = v->line >= v->shown; (void)disp;'
brk hcnt-not-latched         runtime/saturn/vdp2.c 'v->hcnt = (uint16_t)((hi ? dot * 2u : dot << 1) & 0x3FFu);' 'v->hcnt = 0; (void)hi; (void)dot;'
brk latch-despite-exlten     runtime/saturn/vdp2.c 'if (!(reg(regs, VDP2_EXTEN) & 0x0200u)) {' 'if (1) {'
brk status-regs-writable     runtime/saturn/vdp2.c '        return;                                  /* read only */' '        break;'
brk display-off-shows-back   runtime/saturn/vdp2_render.c 'uint32_t c = (tvmd & 0x100u) ? back_color(&s, y) : 0;' 'uint32_t c = back_color(&s, y);'
brk palette-no-number        runtime/saturn/vdp2_render.c 'case CC16:   a = (pal << 4) | d->dot; break;' 'case CC16:   a = d->dot; (void)pal; break;'
brk nibbles-swapped          runtime/saturn/vdp2_render.c 'd->dot = (idx & 1) ? b & 15u : b >> 4;' 'd->dot = (idx & 1) ? b >> 4 : b & 15u;'
brk cell-order-2x2           runtime/saturn/vdp2_render.c '        unsigned cell = (ty / 8) * 2 + tx / 8;' '        unsigned cell = (tx / 8) * 2 + ty / 8;'
brk over-cell-order-2x2      runtime/saturn/vdp2_render.c 'unsigned cell = (ty / 8) * 2 + tx / 8;' 'unsigned cell = (tx / 8) * 2 + ty / 8;'
brk hflip-ignored            runtime/saturn/vdp2_render.c '        if (hf) tx = size - 1 - tx;' '        (void)hf;'
brk over-hflip-ignored       runtime/saturn/vdp2_render.c 'if (hf) tx = size - 1 - tx;' '(void)hf;'
brk plane-size-ignored       runtime/saturn/vdp2_render.c 'unsigned pw = plsz == 0 ? 1 : 2, ph = plsz == 3 ? 2 : 1;   /* 2 ("prohibited") as 2x1 */' 'unsigned pw = 1, ph = 1; (void)plsz;'
brk map-offset-dropped       runtime/saturn/vdp2_render.c 'unsigned v = ((mpof << 6) | mp) & used & ~(pages - 1u);' 'unsigned v = mp & used & ~(pages - 1u);'
brk nbg2-scroll-ignored      runtime/saturn/vdp2_render.c 'L->sx = (R(s, b) & 0x7FFu) << 8;' 'L->sx = 0;'
brk bitmap-width-fixed       runtime/saturn/vdp2_render.c 'L->bm_w = (chctla & 8) ? 1024 : 512;' 'L->bm_w = 512;'
brk cram-mode1-as-0          runtime/saturn/vdp2_render.c 'uint32_t a = (addr & (mode == 1 ? 0x7FFu : 0x3FFu)) * 2u;' 'uint32_t a = (addr & 0x3FFu) * 2u;'
brk rgb555-swapped           runtime/saturn/vdp2_render.c 'uint32_t r = (c & 31u) << 3, g = ((c >> 5) & 31u) << 3, b = ((c >> 10) & 31u) << 3;' 'uint32_t b = (c & 31u) << 3, g = ((c >> 5) & 31u) << 3, r = ((c >> 10) & 31u) << 3;'
brk transparency-always-on   runtime/saturn/vdp2_render.c 'return L->tpon || d->dot != 0;' 'return 1;'
brk colour-limit-ignored     runtime/saturn/vdp2_render.c 'if (L[0].colors == CC2048 || L[0].colors == CC32K) L[2].on = 0;' ''
brk priority-ties-reversed   runtime/saturn/vdp2_render.c 'static const int order[5] = { 4, 0, 1, 2, 3 };' 'static const int order[5] = { 4, 3, 2, 1, 0 };'
brk ratio-inverted           runtime/saturn/vdp2_render.c 'else c = (a * (31u - ratio) + b * (ratio + 1u)) >> 5;' 'else c = (a * (ratio + 1u) + b * (31u - ratio)) >> 5;'
brk add-not-saturating       runtime/saturn/vdp2_render.c 'if (add) { c = a + b; if (c > 255) c = 255; }' 'if (add) { c = (a + b) & 255u; }'
brk offset-unsigned          runtime/saturn/vdp2_render.c 'return (v & 0x100u) ? (int)v - 512 : (int)v; }' 'return (int)v; }'
brk window-end-exclusive     runtime/saturn/vdp2_render.c 'return sx <= ex && x >= sx && x <= ex;' 'return sx <= ex && x >= sx && x < ex;'
brk window-and-or-swapped    runtime/saturn/vdp2_render.c 'return and_logic ? (e0 && e1 && es) : (e0 || e1 || es);' 'return and_logic ? (e0 || e1 || es) : (e0 && e1 && es);'
brk window-hires-halved      runtime/saturn/vdp2_render.c 'w->sx[i] = hires ? sx : sx >> 1;' 'w->sx[i] = sx >> 1;'
brk line-window-stride       runtime/saturn/vdp2_render.c 'uint32_t a = w->lwta[i] + 4u * y;' 'uint32_t a = w->lwta[i] + 2u * y;'
brk back-lines-ignored       runtime/saturn/vdp2_render.c 'if (u & 0x8000u) a += 2u * y;' '(void)y;'
brk line-scroll-stride       runtime/saturn/vdp2_render.c 'uint32_t a = L[i].ls_addr + per * (y / L[i].ls_interval);' 'uint32_t a = L[i].ls_addr + (per + 4u) * (y / L[i].ls_interval);'
brk vcell-scroll-ignored     runtime/saturn/vdp2_render.c 'yc += vscr;' '(void)vscr;'
brk reduction-ignored        runtime/saturn/vdp2_render.c 'uint32_t xc = lx[i][my] + lzx[i][my] * mx;' 'uint32_t xc = lx[i][my] + 0x100u * mx;'
brk mosaic-ignored           runtime/saturn/vdp2_render.c 'unsigned mx = l->mosaic ? x - x % mz_h : x;' 'unsigned mx = x + 0 * mz_h;'
brk rot-table-b-offset       runtime/saturn/vdp2_render.c 'if (p) t += 0x80u;' 'if (p) t += 0x60u;'
brk rot-matrix-b-dropped     runtime/saturn/vdp2_render.c 'o->xsp = fmul(P->a, sx - P->px) + fmul(P->b, sy - P->py)' 'o->xsp = fmul(P->a, sx - P->px) + 0 * fmul(P->b, sy - P->py)'
brk rot-mx-ignored           runtime/saturn/vdp2_render.c '+ P->cx + P->mx;' '+ P->cx;'
brk rot-mx-unsigned          runtime/saturn/vdp2_render.c 'P->mx = sfield(L32(0x44), 29, 6);' 'P->mx = (int64_t)(L32(0x44) & 0x3FFFFFC0u);'
brk rot-kx-ignored           runtime/saturn/vdp2_render.c 'int64_t X = fmul(kx, ln->xsp + ln->ddx * (int64_t)x) + xp;' 'int64_t X = ln->xsp + ln->ddx * (int64_t)x + xp + 0 * kx;'
brk coef-line-step-ignored   runtime/saturn/vdp2_render.c 'o->ka = P->kast + P->dkast * (int64_t)v;' 'o->ka = P->kast;'
brk coef-offset-ignored      runtime/saturn/vdp2_render.c 'P->kbase = P->kword ? of * 0x20000u : (of & 3u) * 0x40000u;' 'P->kbase = 0; (void)of;'
brk coef-top-bit-ignored     runtime/saturn/vdp2_render.c '&v)) return 0;' '&v)) {}'
brk coef-1word-fraction      runtime/saturn/vdp2_render.c '*val = sfield(raw, 14, 0) * (P->kmode == 3 ? 16384 : 64);' '*val = sfield(raw, 14, 0) * (P->kmode == 3 ? 16384 : 128);'
brk rpmd-window-ignored      runtime/saturn/vdp2_render.c 'else if (rpmd == 3) p = rp_wctl &&' 'else if (rpmd == 3) p = 0 && rp_wctl &&'
brk rpmd-coef-ignored        runtime/saturn/vdp2_render.c 'p = coef_read(&s, &P[0]' 'p = 0 * coef_read(&s, &P[0]'
brk over-character-ignored   runtime/saturn/vdp2_render.c 'return name_dot(s, L, L->ovpn, 1,' 'if (0) return name_dot(s, L, L->ovpn, 1,'
brk over-transparent-ignored runtime/saturn/vdp2_render.c 'if (x < 0 || y < 0 || x >= w || y >= h) return 0;' ''
brk over-512-ignored         runtime/saturn/vdp2_render.c 'if (x < 0 || y < 0 || x >= 512 || y >= 512) return 0;' ''
brk rot-maps-b-use-a         runtime/saturn/vdp2_render.c 'uint16_t m = R(s, 0x050 + 0x10u * (unsigned)p + 2u * (i / 2));' 'uint16_t m = R(s, 0x050 + 0u * (unsigned)p + 2u * (i / 2));'
brk rot-bitmap-address       runtime/saturn/vdp2_render.c '    L->bm_addr = (mpof * 0x20000u) & VRAM_MASK;
    /* no scroll' '    L->bm_addr = 0;
    /* no scroll'
brk rbg0-priority-reg        runtime/saturn/vdp2_render.c 'L->pri = R(s, 0x0FC) & 7u;' 'L->pri = (R(s, 0x0FC) >> 8) & 7u;'
brk rbg1-uses-param-a        runtime/saturn/vdp2_render.c 'int p = i == 0 ? 1 : 0, per_dot = 1;' 'int p = 0, per_dot = 1;'
brk rbg1-keeps-nbgs          runtime/saturn/vdp2_render.c '        L[1].on = L[2].on = L[3].on = 0;
        L[0].on = L[0].pri != 0;' '        L[0].on = L[0].pri != 0;'
brk key-z-sends-b            runtime/frontend/padmap.c 'case SDL_SCANCODE_Z:      return PAD_A;' 'case SDL_SCANCODE_Z:      return PAD_B;'
brk stick-threshold-off      runtime/frontend/padmap.c 'if (lx >= half)  b |= PAD_RIGHT;' 'if (lx > half)  b |= PAD_RIGHT;'
brk frontend-drops-pads      runtime/frontend/pads.c '    SDL_Gamepad *g = SDL_OpenGamepad(id);
    if (!g) return;' '    SDL_Gamepad *g = NULL;
    if (!g) return;'
brk screenshot-frame-early   runtime/frontend/frontend.c 'while (!quit && !f->quit && (!frames || frame < frames)) {' 'while (!quit && !f->quit && (!frames || frame + 1 < frames)) {'
brk pixel-line-changed       tests/vdp2/priority.s '; PIXEL 0,0=F80000 319,31=F80000' '; PIXEL 0,0=F80000 319,31=F80001'
brk reference-dot-changed    ! 'python3 -I scripts/png-poke.py tests/vdp2/ref/rot_rotate.png 200 100 123456' ''

# ---- step 7: VDP1 and the sprite layer ----
V1=runtime/saturn/vdp1.c
VD=runtime/saturn/vdp1_draw.c
VR=runtime/saturn/vdp2_render.c
brk v1-no-erase-one-cycle    $V1 'if (v->field_mode == VDP1_ONE_CYCLE || v->field_mode == VDP1_MANUAL_ERASE' 'if (v->field_mode == VDP1_MANUAL_ERASE'
brk v1-erase-x-units-8bpp    $V1 'unsigned unit = bpp8 ? 16u : 8u;' 'unsigned unit = 8u;'
brk v1-erase-right-edge      $V1 '* unit) - 1, y3' '* unit), y3'
brk v1-erase-drawn-buffer    $V1 'uint8_t *fb = st->vdp1_fb[v->draw ^ 1u];' 'uint8_t *fb = st->vdp1_fb[v->draw];'
brk v1-fct-every-field       $V1 '    } else if (v->field_mode != VDP1_ONE_CYCLE) {
        v->field_mode = VDP1_MANUAL_IDLE;
    }' '    }'
brk v1-ptm2-ignored          $V1 'if (v->ptm == 2) {' 'if (v->ptm == 3) {'
brk v1-cef-at-once           $V1 'if (v->busy && t >= v->end) e |= 2u;' 'if (v->busy) e |= 2u;'
brk v1-bef-lost-auto-draw    $V1 '        v->edsr = cef;                          /* the change has set BEF already */' ''
brk v1-lopr-not-saved        $V1 'v->lopr = v->copr;' ''
brk v1-endr-ignored          $V1 'if (v->busy) { v->busy = 0; v->end = VDP1_NEVER; }' ''
brk v1-modr-bits             $V1 '((v->fbcr & 0x1Eu) << 3)' '((v->fbcr & 0x1Fu) << 3)'
brk v1-dot-time              runtime/saturn/vdp1.h '#define VDP1_CYCLES_DOT     1u' '#define VDP1_CYCLES_DOT     2u'
brk v1-end-irq-not-raised    runtime/saturn/saturn.c 'scu_raise(&s->st.scu, SCU_SPRITE_END);
                scu_factor(s, SCU_F_SPRITE, ev);' 'scu_factor(s, SCU_F_SPRITE, ev);'
brk v1-end-not-scheduled     runtime/saturn/saturn.c '        t = min64(t, vdp1_next(&s->st.vdp1));' ''
brk v1-no-field-change       runtime/saturn/saturn.c '            if (act & VDP2_ACT_VDP1_CHANGE) vdp1_field_change(&s->st, eb);' ''
brk v1-cpu-reaches-shown     runtime/saturn/saturn.c 's->st.vdp1_fb[s->st.vdp1.draw & 1u]' 's->st.vdp1_fb[(s->st.vdp1.draw ^ 1u) & 1u]'
brk v1-call-no-return        $VD 'if (in_call) { a = ret; in_call = 0; }' 'if (in_call) { a += 0x20; in_call = 0; }'
brk v1-skip-draws-anyway     $VD 'if (!(jp & 4u)) draw_command(&c, a, ctrl);' 'draw_command(&c, a, ctrl);'
brk v1-bank64-unmasked       $VD 'case 2:  return (uint16_t)((c->colr & 0xFFC0u) | (t & 0x3Fu));' 'case 2:  return (uint16_t)((c->colr & 0xFFC0u) | t);'
brk v1-lut-index             $VD 'V16(c, (uint32_t)c->colr * 8u + t * 2u)' 'V16(c, (uint32_t)c->colr * 8u + t)'
brk v1-transparent-drawn     $VD 'if (!c->spd && is_clear(c->cmode, t)) continue;' ''
brk v1-first-end-code-ends   $VD 'if (ends >= 2) break;' 'if (ends >= 1) break;'
brk v1-end-code-per-dot      $VD 'if ((int64_t)u != last_u) ends++;' 'ends++;'
brk v1-hflip-ignored         $VD 'if (c->flipx) u = c->tw - 1 - u;' ''
brk v1-vflip-ignored         $VD 'if (c->flipy) v = c->th - 1 - v;' ''
brk v1-zoom-centre-rounding  $VD 'case 2:  x0 = xa - half_down(wb); x1 = xa + half_down(wb + 1); break;' 'case 2:  x0 = xa - half_down(wb + 1); x1 = xa + half_down(wb); break;'
brk v1-zoom-lower-right      $VD 'case 3:  y0 = ya - hb; y1 = ya; break;' 'case 3:  y0 = ya; y1 = ya + hb; break;'
brk v1-rounding-halves-down  $VD 'return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b));' 'return a >= 0 ? (2 * a + b - 1) / (2 * b) : -((-2 * a + b - 1) / (2 * b));'
brk v1-no-extra-dot          $VD 'if (aa && i > 0 && x != ox && y != oy) {' 'if (0 && aa && i > 0 && x != ox && y != oy) {'
brk v1-texture-row           $VD 'unsigned v = c->textured ? (unsigned)(((uint64_t)i * c->th) / m) : 0;' 'unsigned v = c->textured ? (unsigned)(((uint64_t)i * c->th) / (m + 1)) : 0;'
brk v1-gouraud-15            $VD '(int)((g >> sh) & 31u) - 16;' '(int)((g >> sh) & 31u) - 15;'
brk v1-half-transp-any-dot   $VD 'out = (old & 0x8000u) ? vdp1_average(col, old) : col;' 'out = vdp1_average(col, old);'
brk v1-shadow-palette-dots   $VD '            if (!(old & 0x8000u)) return;
' ''
brk v1-mon-ignored           $VD 'out = (uint16_t)(old | 0x8000u);' 'out = old;'
brk v1-mesh-parity           $VD 'if (c->mesh && ((x ^ y) & 1)) return;' 'if (c->mesh && !((x ^ y) & 1)) return;'
brk v1-user-clip-reversed    $VD 'if (inside == c->clip_out) return;' 'if (inside != c->clip_out) return;'
brk v1-local-ignored         $VD 'int32_t lx = v->local_x, ly = v->local_y;' 'int32_t lx = 0, ly = 0;'
brk v1-sysclip-edge          $VD 'if (x > v->sys_x2 || y > v->sys_y2) return;' 'if (x >= v->sys_x2 || y > v->sys_y2) return;'
brk v1-8bpp-high-byte        $VD 'c->fb[i] = (uint8_t)col;' 'c->fb[i] = (uint8_t)(col >> 8);'
brk sp-type3-bits-shifted    $VR '{ 13, 2, 11, 2, 11, 1 }' '{ 12, 2, 11, 2, 11, 1 }'
brk sp-pri-register-half     $VR 'sp.pri[n] = (uint8_t)((R(&s, 0x0F0 + 2u * (n >> 1)) >> ((n & 1u) ? 8 : 0)) & 7u);' 'sp.pri[n] = (uint8_t)((R(&s, 0x0F0 + 2u * (n >> 1)) >> ((n & 1u) ? 0 : 8)) & 7u);'
brk sp-ratio-register-half   $VR 'sp.ccrt[n] = (uint8_t)((R(&s, 0x100 + 2u * (n >> 1)) >> ((n & 1u) ? 8 : 0)) & 31u);' 'sp.ccrt[n] = (uint8_t)((R(&s, 0x100 + 2u * (n >> 1)) >> ((n & 1u) ? 0 : 8)) & 31u);'
brk sp-loses-ties            $VR '(who[0] < 0 || sd.pri >= prio[0])) {' '(who[0] < 0 || sd.pri > prio[0])) {'
brk sp-caos-dropped          $VR 'uint32_t a = (dc + (sp->caos << 8)) & 0x7FFu;' 'uint32_t a = dc & 0x7FFu;'
brk sp-shown-buffer-wrong    $VR 'sp.fb = st->vdp1_fb[(st->vdp1.draw ^ 1u) & 1u];' 'sp.fb = st->vdp1_fb[st->vdp1.draw & 1u];'
brk sp-spclmd-ignored        $VR 'if (!sp->bpp8 && sp->mixed && (v & 0x8000u)) {' 'if (0) {'
brk sp-cc-msb-reversed       $VR 'o->ccok = cram_msb(s, a);' 'o->ccok = !cram_msb(s, a);'
brk sp-cc-cond0-strict       $VR 'if (sp->ccc == 0) o->ccok = o->pri <= sp->ccn;' 'if (sp->ccc == 0) o->ccok = o->pri < sp->ccn;'
brk sp-offset-ignored        $VR 'coen = sp_coen; cosl = sp_cosl;' 'coen = 0; cosl = sp_cosl; (void)sp_coen;'
brk sp-window-inverted       $VR 'int es = usesw ? w->sw ^ (int)((wctl >> 4) & 1) : and_logic;' 'int es = usesw ? !w->sw ^ (int)((wctl >> 4) & 1) : and_logic;'
brk sp-transparency-window   $VR 'if (sd.kind != SPR_NONE && sp_wctl && win_effective(&s, &win, sp_wctl, x, y)) sd.kind = SPR_NONE;' ''
brk sp-normal-shadow-code    $VR 'if (dc == dcmask - 1u) {' 'if (dc == dcmask) {'
brk sp-shadow-not-halving    $VR 'shadow = (sdctl >> (who[0] < 0 ? 5 : who[0])) & 1u;' 'shadow = 0;'
brk sp-sprite-shadow-off     $VR 'shadow = sd.kind == SPR_SPRITE_SHADOW;' 'shadow = 0;'
brk sp-tpsdsl-ignored        $VR 'if (sd.kind == SPR_TP_SHADOW && !(sdctl & 0x100u)) sd.kind = SPR_NONE;' ''
brk sp-dc0-shown             $VR '} else if (dc == 0) {' '} else if (0) {'
brk vdp1-pixel-line-changed  tests/vdp1/scaled.s '; PIXEL 0,0=080000' '; PIXEL 0,0=080001'
brk vdp1-expect-changed      tests/vdp1/jumps_irq.s 'r6=0x30' 'r6=0x31'
brk vdp1-reference-changed   ! 'python3 -I scripts/png-poke.py tests/vdp1/ref/distorted.png 200 100 123456' ''

# ---- step 8: SCU timers, DMA, DSP ----
SU=runtime/saturn/scu.c; SD=runtime/saturn/scu_dma.c; SP=runtime/saturn/scu_dsp.c; SS=runtime/saturn/saturn.c; SH=runtime/saturn/saturn.h
brk scu-t0-not-cleared       $SU '    s->t0count = 0;
    return (s->t1md' '    return (s->t1md'
brk scu-t0c0-no-irq          $SU 'return (s->t1md & 1u) && s->t0c == 0;' 'return 0;'
brk scu-t1-2-cycles          runtime/saturn/scu.h '#define SCU_T1_CYCLES 4u' '#define SCU_T1_CYCLES 2u'
brk scu-t1s0-not-512         $SU '(s->t1s ? s->t1s : 512u)' '(s->t1s ? s->t1s : 511u)'
brk scu-t1md-ignored         $SU '(!(s->t1md & 0x100u) || match)' '(1 || match)'
brk scu-aiack-kept           $SU 'if (b >= 16) s->aiack = 0;' ''
brk dma-count-mask           $SD 'uint32_t cmask = l ? 0xFFFu : 0xFFFFFu;' 'uint32_t cmask = 0xFFFFFu;'
brk dma-read-add0-ignored    $SD 'if (radd || scu_bus_of(r) == SCU_BUS_B) {' 'if (1) {'
brk dma-bbus-add-ignored     $SD 'if (scu_bus_of(w) == SCU_BUS_B && wa != 2) {' 'if (0) {'
brk dma-rup-ignored          $SD 'if (d->md & 0x10000u) d->r = r;' ''
brk dma-indirect-bit27       $SD 'if (rr & 0x88000000u) break;' 'if (rr & 0x80000000u) break;'
brk dma-indirect-wup         $SD 'if (!illegal && (d->md & 0x100u)) d->w = p & SAT_ADDR_MASK;' ''
brk dma-same-bus-allowed     $SD 'br != bw && ' ''
brk dma-vdp2-read-allowed    $SD ' && !scu_is_vdp2(r)' ''
brk dma-time-per-long        $SH '#define SCU_DMA_LONG_CYCLES  4u' '#define SCU_DMA_LONG_CYCLES  3u'
brk dma-end-not-raised       $SU 'scu_raise(s, dma_end_bit[l]);' ''
brk dma-busy-protected       $SU '    /* a running transfer has its own copy' '    if (d->end != SCU_NEVER) return 0;
    /* a running transfer has its own copy'
brk dma-hblank-factor        $SS 'scu_factor(s, SCU_F_HBIN, t);' ''
brk dma-sprite-factor        $SS 'scu_factor(s, SCU_F_SPRITE, ev);' ''
brk dma-timer1-factor        $SS 'if (act & SCU_EV_TIMER1) scu_factor(s, SCU_F_TIMER1, eu);' ''
brk dsp-xor-as-or            $SP 'case 3: r = acl ^ pl;' 'case 3: r = acl | pl;'
brk dsp-sub-no-carry         $SP 'd->c = (uint8_t)((dif >> 32) & 1u);' 'd->c = 0;'
brk dsp-ad2-32-bits          $SP 'uint64_t sum = (A & M48) + (P & M48);' 'uint64_t sum = (A & 0xFFFFFFFFull) + (P & 0xFFFFFFFFull);'
brk dsp-rr-as-shift          $SP 'case 9:  r = (acl >> 1) | (acl << 31);' 'case 9:  r = (acl >> 1);'
brk dsp-rl8-carry            $SP '(acl >> 24) & 1u; alu' '(acl >> 31) & 1u; alu'
brk dsp-mul-unsigned         $SP '(uint64_t)((int64_t)(int32_t)d->rx * (int64_t)(int32_t)d->ry)' '((uint64_t)d->rx * d->ry)'
brk dsp-ct-no-increment      $SP 'if (mv.inc[x]) d->ct[x] = ' 'if (0) d->ct[x] = '
brk dsp-ct-increment-wins    $SP '        if (mv.inc[x]) d->ct[x] = (uint8_t)((d->ct[x] + 1u) & 0x3Fu);
        if (mv.ctset[x] >= 0) d->ct[x] = (uint8_t)mv.ctset[x];' '        if (mv.ctset[x] >= 0) d->ct[x] = (uint8_t)mv.ctset[x];
        if (mv.inc[x]) d->ct[x] = (uint8_t)((d->ct[x] + 1u) & 0x3Fu);'
brk dsp-cond-inverted        $SP 'return (f != 0) == ((c >> 5) & 1u);' 'return (f != 0) != ((c >> 5) & 1u);'
brk dsp-t0-ignored           $SP 'if (c & 8u) f |= (unsigned)t0(d);' ''
brk dsp-jmp-no-delay-slot    $SP 'd->pc = (uint8_t)ins;
        return 0;
    case 0xE:' '{ d->pc = (uint8_t)ins; d->next = 0; }
        return 0;
    case 0xE:'
brk dsp-lps-once-less        $SP 'if (!looped || !d->lop) {' 'if (!looped || d->lop <= 1u) {'
brk dsp-top-not-saved        $SP '        d->top = (uint8_t)(d->pc - 1u);          /* the delay slot, already fetched */
' ''
brk dsp-dmah-moves-address   $SP 'if (!hold) {' 'if (1) {'
brk dsp-dma-no-wait          $SP 'if (d->steps < d->t0_until) d->steps = d->t0_until;' ''
brk dsp-step-1-cycle         $SH '#define SCU_DSP_STEP_CYCLES  2u' '#define SCU_DSP_STEP_CYCLES  1u'
brk dsp-endi-no-irq          $SP '        if (ended == 2) { d->e = 1; scu_raise(&s->st.scu, SCU_DSP_END); }
    } else look_ahead(d);' '        if (ended == 2) d->e = 1;
    } else look_ahead(d);'
brk dsp-ppaf-keeps-v         $SU 'if (side) { s->dsp.v = 0; s->dsp.e = 0; }' 'if (side) s->dsp.e = 0;'
brk scu-expect-changed       tests/scu/dma.s 'r1=0x05A00110' 'r1=0x05A00114'

# ---- step 9: the 68000, its assembler, the SCSP, sound on the machine ----
RM=runtime/m68k/m68k.c; MA=tools/m68kasm/m68kasm.c; SC=runtime/saturn/scsp.c; SL=runtime/saturn/scsp_slot.c; SDP=runtime/saturn/scsp_dsp.c; SN=runtime/saturn/sound.c
brk m68k-add-overflow        $RM 'if ((~(s ^ d) & (s ^ r)) & msb) f |= VF;' 'if (((s ^ d) & (s ^ r)) & msb) f |= VF;'
brk m68k-sub-borrow-x        $RM 'if ((uint64_t)s + (uint32_t)x > d) f |= CF;' 'if ((uint64_t)s > d) f |= CF;'
brk m68k-addx-z-cleared      $RM 'if (keepz) { if (r) set_ccr(c, 0, ZF); }' 'if (keepz) { set_ccr(c, r ? 0 : ZF, ZF); }'
brk m68k-cond-ge             $RM 'case 12: return N == V;         /* GE */' 'case 12: return !N;             /* GE */'
brk m68k-asl-no-overflow     $RM 'if (kind == 0 && ((nv ^ v) & msb)) vflag = 1;' ''
brk m68k-roxl-x-kept         $RM 'if (kind == 2) xb = (unsigned)carry;' ''
brk m68k-rotate-sets-x       $RM 'if (kind != 3) { which |= XF;' 'if (1) { which |= XF;'
brk m68k-abcd-carry          $RM 'if (r > 0x99) { r += 0x60; carry = 1; }' 'if (r > 0x9F) { r += 0x60; carry = 1; }'
brk m68k-sbcd-low-digit      $RM 'if (lo < 0) r -= 6;' ''
brk m68k-divu-overflow-n     $RM 'if (q > 0xFFFF) set_ccr(c, NF | VF, NF | ZF | VF | CF);' 'if (q > 0xFFFF) set_ccr(c, VF, NF | ZF | VF | CF);'
brk m68k-divs-remainder-sign $RM 'int64_t q = (int64_t)dv / sv, rm = (int64_t)dv % sv;' 'int64_t q = (int64_t)dv / sv, rm = (int64_t)dv % sv; if (rm < 0) rm = -rm;'
brk m68k-div-zero-keeps-c    $RM 'set_ccr(c, 0, CF);
        exception(x, M68K_VEC_ZERO_DIVIDE' 'exception(x, M68K_VEC_ZERO_DIVIDE'
brk m68k-mul-cycles          $RM 'x->cyc += 38 + 2 * n + ea_time(mode, reg, 2);' 'x->cyc += 38 + ea_time(mode, reg, 2);'
brk m68k-a7-byte-step        $RM 'return (sz == 1 && reg == 7) ? 2u : (uint32_t)sz;' 'return (uint32_t)sz;'
brk m68k-predec-late         $RM 'case 4: e->kind = EA_MEM; c->a[reg] -= step_of(reg, sz); e->addr = c->a[reg]; return;' 'case 4: e->kind = EA_MEM; e->addr = c->a[reg]; c->a[reg] -= step_of(reg, sz); return;'
brk m68k-index-word-not-sx   $RM 'if (!(ext & 0x0800)) xn = (uint32_t)(int32_t)(int16_t)xn;' ''
brk m68k-pc-relative-base    $RM 'case 2: { uint32_t pc = c->pc; e->kind' 'case 2: { uint32_t pc = c->pc + 2; e->kind'
brk m68k-ea-time-abs-long    $RM 'case 1: return l ? 16 : 12;     /* abs.l */' 'case 1: return l ? 16 : 8;      /* abs.l */'
brk m68k-movem-cycles        $RM 'x->cyc += 8 + per * n;' 'x->cyc += 8 + per * (n + 1);'
brk m68k-bcc-taken-cycles    $RM 'if (cond(c, cc)) { c->pc = base + (uint32_t)disp; x->cyc += 10; }' 'if (cond(c, cc)) { c->pc = base + (uint32_t)disp; x->cyc += 8; }'
brk m68k-shift-cycles        $RM 'x->cyc += (sz == 4 ? 8 : 6) + 2 * cnt;' 'x->cyc += (sz == 4 ? 8 : 6) + cnt;'
brk m68k-irq-mask-ignored    $RM 'if (c->nmi || c->ipl > mask) {' 'if (c->nmi || c->ipl) {'
brk m68k-irq-mask-not-raised $RM '& ~M68K_SR_I) | (level << 8)));' '& ~M68K_SR_I)));'
brk m68k-autovector-off      $RM 'c->pc = rl(x, (M68K_VEC_AUTOVECTOR + level) * 4u);' 'c->pc = rl(x, (M68K_VEC_AUTOVECTOR + level - 1) * 4u);'
brk m68k-frame-order         $RM '    push32(x, pc);
    push16(x, old);
    c->pc = rl(x, vec * 4u);' '    push16(x, old);
    push32(x, pc);
    c->pc = rl(x, vec * 4u);'
brk m68k-nmi-no-edge         $RM 'if (level == 7 && c->ipl != 7) c->nmi = 1;' ''
brk m68k-privilege-ignored   $RM '#define PRIV() do { if (!super(c))' '#define PRIV() do { if (0 && !super(c))'
brk m68k-double-fault-runs   $RM '    if (c->in_group0) {            /* double fault: the CPU halts */' '    if (0) {'
brk m68k-reset-clocks        $RM '    c->cycles += 40;' '    c->cycles += 36;'
brk m68k-trace-ignored       $RM 'if (trace && c->exceptions == before)' 'if (0 && trace && c->exceptions == before)'
brk m68k-test-removed        -   tests/m68k/bcd.s ''
brk m68k-expect-changed      tests/m68k/interrupts.s 'cycles=2234' 'cycles=2235'
brk asm68-moveq-register     $MA 'put(e, 0x7000u | (unsigned)b->reg << 9 | ((unsigned)a->val & 0xFF));' 'put(e, 0x7000u | (unsigned)b->reg << 8 | ((unsigned)a->val & 0xFF));'
brk asm68-branch-base        $MA '*d = o->val - (int64_t)(e->pc + 2);' '*d = o->val - (int64_t)(e->pc + 4);'
brk asm68-move-dst-fields    $MA 'put(e, size << 12 | (dst & 7) << 9 | (dst >> 3) << 6 | ea_bits(a));' 'put(e, size << 12 | (dst >> 3) << 9 | (dst & 7) << 6 | ea_bits(a));'
brk asm68-addq-zero          $MA 'range(e, a->val, 1, 8, "quick value")' 'range(e, a->val, 0, 8, "quick value")'
brk scsp-key-on-released     $SL 'if (kb && (sl->eg_state == SCSP_EG_OFF || sl->eg_state == SCSP_EG_RELEASE)) {' 'if (kb && sl->eg_state == SCSP_EG_OFF) {'
brk scsp-loop-normal         $SL 'sl->phase -= ((sl->phase - lea * one) / (len * one) + 1) * len * one;' 'sl->phase = lsa * one;'
brk scsp-loop-reverse        $SL 'if (mode == 2u) {           /* reverse: from LSA on, play LEA down */' 'if (0) {'
brk scsp-loop-alternate      $SL 'if (mode == 3u) { sl->phase = 2 * lsa * one - sl->phase; sl->backward = 0; }' 'if (0) { }'
brk scsp-loop-off-runs-on    $SL '    case 0:
        sl->eg = 0x3FF;
        sl->eg_state = SCSP_EG_OFF;' '    case 0:'
brk scsp-pcm8-not-shifted    $SL 'if (pcm8) v = (int16_t)(uint16_t)(ram[a] << 8);' 'if (pcm8) v = (int16_t)(int8_t)ram[a];'
brk scsp-sbctl-ignored       $SL 'if (r[0] & 0x200u) u ^= 0x7FFFu;' ''
brk scsp-pitch-octave        $SL '<< (oct_of(r) + 8);' '<< (oct_of(r) + 9);'
brk scsp-no-interpolation    $SL 'int32_t smp = s0 + (int32_t)(((int64_t)(s1 - s0) * frac) >> 12);' 'int32_t smp = s0;'
brk scsp-eg-step-timing      $SL 'unsigned u = 12u - (unsigned)(rate >> 2);' 'unsigned u = 13u - (unsigned)(rate >> 2);'
brk scsp-eg-attack-shift     $SL 'unsigned n = rate <= 0x30 ? 4u : attack_n[rate - 0x31][idx];' 'unsigned n = rate <= 0x30 ? 4u : attack_n[rate - 0x31][idx] + 1u;'
brk scsp-eg-krs-ignored      $SL 'int e = krs == 15u ? (int)(2 * rate) :' 'int e = 1 ? (int)(2 * rate) :'
brk scsp-dl-compare          $SL '(sl->eg >> 5) >= dl' '(sl->eg >> 4) >= dl'
brk scsp-tl-scale            $SL '(r[6] & 0xFFu) * 8u + alfo' '(r[6] & 0xFFu) * 4u + alfo'
brk scsp-eghold-ignored      $SL '(r[4] >> 5) & 1u)) ? 0u : sl->eg;' '(r[4] >> 5) & 0u)) ? 0u : sl->eg;'
brk scsp-stack-ring-index    $SL 's->sous[(32u * n + slot) & 63u] = v;' 's->sous[(32u * n + slot + 1) & 63u] = v;'
brk scsp-stack-late-slots    $SL 'if (s->pend_wr[c]) stack_write(s, n - 1u, 27u + c, s->pend_out[c]);' 'if (s->pend_wr[c]) stack_write(s, n, 27u + c, s->pend_out[c]);'
brk scsp-fm-depth            $SL '(((int64_t)zd << mdl) >> 15) % 1024' '(((int64_t)zd << mdl) >> 16) % 1024'
brk scsp-lfo-period          $SL 'lfo_period[(r[9] >> 10) & 31u] >> 8)' 'lfo_period[(r[9] >> 10) & 31u] >> 7)'
brk scsp-alfo-depth          $SL '(apos << (alfos + 2)) >> 8' '(apos << (alfos + 1)) >> 8'
brk scsp-plfo-depth          $SL 'step += (step * plfo) >> (16 - plfos);' 'step += (step * plfo) >> (15 - plfos);'
brk scsp-mixs-level          $SL '(scsp_level(out, (7u - imxl) * 128u) << 4)' '(scsp_level(out, (7u - imxl) * 128u) << 3)'
brk scsp-pan-side            $SC 'unsigned al = base + ((pan & 0x10u) ? 0 : side), ar = base + ((pan & 0x10u) ? side : 0);' 'unsigned al = base + ((pan & 0x10u) ? side : 0), ar = base + ((pan & 0x10u) ? 0 : side);'
brk scsp-mvol-step           $SC 'l = scsp_level(l, (15u - mvol) * 64u);' 'l = scsp_level(l, (15u - mvol) * 128u);'
brk scsp-timer-off-by-one    $SC 'if (++s->timer[i] == 0xFF) cause(s, SCSP_INT_TIMER_A + i);' 'if (++s->timer[i] == 0x00) cause(s, SCSP_INT_TIMER_A + i);'
brk scsp-irq-level-wrong     $SC 'unsigned k = b < 7 ? b : 7;' 'unsigned k = b < 7 ? b : 6;'
brk scsp-scipd-any-bit       $SC 'case 0x420: s->scipd |= m & 0x20u; irq = 1; break;' 'case 0x420: s->scipd |= m; irq = 1; break;'
brk scsp-read-mask           $SC '0x03FF, 0xFFFF, 0x7BFF, 0xFFFF, 0x007F, 0xFFFF' '0x03FF, 0xFFFF, 0x7FFF, 0xFFFF, 0x007F, 0xFFFF'
brk scsp-noise-taps          $SC '? 0x80200003u : 0u);' '? 0x80200001u : 0u);'
brk scsp-dma-direction       $SC '        if (to_ram) {' '        if (!to_ram) {'
brk scsp-main-write-late     $SC 'return from_main ? main_irq(s) : 0;' 'return 0;'
brk scsp-dsp-shift-saturate  $SDP 'case 1: shifted = sat24(s->acc * 2); break;' 'case 1: shifted = sx(s->acc * 2, 24); break;'
brk scsp-dsp-ysel-field      $SDP 'ysel = (w[1] >> 13) & 3u' 'ysel = (w[1] >> 12) & 3u'
brk scsp-dsp-read-1-step     $SDP 'if (s->mrd_valid[1]) { s->mem_latch = s->mrd_val[1]; s->mem_latch_nofl = s->mrd_nofl[1]; }' 'if (s->mrd_valid[0]) { s->mem_latch = s->mrd_val[0]; s->mem_latch_nofl = s->mrd_nofl[0]; }'
brk scsp-dsp-float-exponent  $SDP 'while (e < 12u && ' 'while (e < 11u && '
brk scsp-dsp-ring-size       $SDP 'static const uint32_t ring_mask[4] = { 0x1FFF,' 'static const uint32_t ring_mask[4] = { 0x0FFF,'
brk sound-sample-length      $SN 'uint64_t n = s->rem / SCSP_RATE;' 'uint64_t n = s->rem / SCSP_RATE + 1;'
brk sound-68k-in-jumps       $SN 'uint64_t target = s->samples * SCSP_CPU_CLOCKS + SCSP_CPU_CLOCKS * in / span;' 'uint64_t target = s->samples * SCSP_CPU_CLOCKS; (void)in;'
brk sound-boundary-no-event  $SS 'if ((a->cpu_on || a->mcieb) &&' 'if (0 &&'
brk sound-request-not-raised $SS 'scu_raise(&s->st.scu, SCU_SOUND_REQ);' ''
brk sound-ram-no-sync        $SS '    snd_sync(s, now(s));
    return s->st.sound + (a & SCSP_RAM_MASK);' '    return s->st.sound + (a & SCSP_RAM_MASK);'
brk sound-sndon-ignored      runtime/saturn/smpc.c 'act |= SMPC_ACT_SOUND_ON;' ''
brk sound-value-changed      tests/sound/mainplay.s '; SOUND first=16384,11088' '; SOUND first=16384,11089'
brk sound-reference-changed  ! 'python3 -I -c "p=\"tests/sound/ref/tone.wav\"; d=bytearray(open(p,\"rb\").read()); d[44+4*600] ^= 1; open(p,\"wb\").write(d)"' ''
brk frontend-beep-changed    ! 'python3 -I -c "p=\"tests/frontend/ref/beep.wav\"; d=bytearray(open(p,\"rb\").read()); d[44+4*3000] ^= 1; open(p,\"wb\").write(d)"' ''
brk satview-wav-empty        runtime/frontend/frontend.c 'if (a->wav_on) wav_add(&a->wav, l, r);' ''

# ---- step 10: discs with every track, the CD block ----
CB=runtime/saturn/cdblock.c
CS=runtime/disc/cdsector.c
brk cd-edc-poly              $CS '((c & 1u) ? 0xD8018001u : 0u)' '((c & 1u) ? 0xD8018003u : 0u)'
brk cd-q-parity-step         $CS 'ecc_family(raw + 12, 52, 43, 86, 88, raw + 2248);' 'ecc_family(raw + 12, 52, 43, 86, 86, raw + 2248);'
brk cd-form2-edc-range       $CS 'put_edc(raw + 2348, cd_edc(raw + 16, 2332));' 'put_edc(raw + 2348, cd_edc(raw + 24, 2324));'
brk cd-cue-pregap-off1       runtime/disc/disc.c 't->pregap_fad = t->fad - t->pregap_file - c->gap;' 't->pregap_fad = t->fad - t->pregap_file - c->gap + 1;'
brk cd-cue-next-file-start   runtime/disc/disc.c 'delta = (int64_t)d->track[i - 1].end;' 'delta = (int64_t)d->track[i - 1].end + 1;'
brk mkdisc-no-file-number    tools/mkdisc/mkdisc_lib.c '                h[0] = f->fn;' '                h[0] = 0;'
brk cd-report-ctrl           $CB 'uint8_t ctladr = audio ? 0x01 : 0x41;' 'uint8_t ctladr = audio ? 0x01 : 0x01;'
brk cd-response-early        runtime/saturn/cdblock.h '#define CD_RESP_SAMPLES   3u' '#define CD_RESP_SAMPLES   2u'
brk cd-cycle-2x              runtime/saturn/cdblock.h '#define CD_TICK_2X        294u' '#define CD_TICK_2X        295u'
brk cd-periodic-period       runtime/saturn/cdblock.h '#define CD_TICK_IDLE      735u' '#define CD_TICK_IDLE      736u'
brk cd-seek-distance         $CB 'c->wait_ticks = CD_SEEK_TICKS + dist / CD_SEEK_PER;' 'c->wait_ticks = CD_SEEK_TICKS;'
brk cd-audio-at-2x           $CB '            c->status = CD_PLAY;
            period = CD_TICK_1X;' '            c->status = CD_PLAY;
            period = CD_TICK_2X;'
brk cd-filter-fn-ignored     $CB 'if ((fl->mode & 0x01) && x->fn != fl->fn) sub = 0;' ''
brk cd-filter-cn-ignored     $CB 'if ((fl->mode & 0x02) && x->cn != fl->cn) sub = 0;' ''
brk cd-filter-sm-ignored     $CB 'if ((fl->mode & 0x04) && (x->sm & fl->smmask) != fl->smval) sub = 0;' ''
brk cd-filter-no-reverse     $CB 'if (fl->mode & 0x10) sub = !sub;' ''
brk cd-filter-range-end      $CB 'x->fad - fl->fad < fl->range' 'x->fad - fl->fad <= fl->range'
brk cd-false-chain-cut       $CB '        f = fl->false_conn;' '        f = CD_NONE;'
brk cd-unconnected-kept      $CB '    free_sector(c, s);
    return CD_NONE;' '    c->part[0][c->part_n[0]++] = (uint8_t)s;
    return 0;'
brk cd-delete-order          $CB 'memmove(&c->part[p][pos], &c->part[p][pos + n], c->part_n[p] - pos - n);' ''
brk cd-buffer-full-ignored   $CB 'if (c->cd_conn < CD_SELECTORS && !sectors_free(c)) {' 'if (0) {'
brk cd-buffer-full-no-resume $CB '            c->status = CD_PAUSE;
            period = read_period(c, d, c->fad);
            break;' '            enter_pause(c);
            break;'
brk cd-raw-offset            $CB 'case 3: *off = 0;  *len = 2352; break;' 'case 3: *off = 2;  *len = 2352; break;'
brk cd-mode2-data-offset     $CB 'if (x->data[15] == 2) { *off = 24;' 'if (x->data[15] == 2) { *off = 16;'
brk cd-getdel-keeps          $CB 'if (c->xfer == CD_X_GETDEL) remove_from(c, c->xfer_part, c->xfer_spos, c->xfer_n, 1);' ''
brk cd-put-offset            $CB 'static const unsigned off[4] = { 16, 16, 12, 0 };' 'static const unsigned off[4] = { 24, 16, 12, 0 };'
brk cd-copy-moves            $CB 'if (op == 0x66) remove_from(c, hi3, pos, n, 0);' 'if (op == 0x66 || op == 0x65) remove_from(c, hi3, pos, n, 0);'
brk cd-search-strict         $CB 'if (f <= p24b && (' 'if (f < p24b && ('
brk cd-end-transfer-count    $CB 'else words = c->xfer_done < c->xfer_words ? c->xfer_done : c->xfer_words;' 'else words = c->xfer_words;'
brk cd-toc-leadout           $CB '    be32(b + 404, d->leadout);' '    be32(b + 404, d->leadout - 1);'
brk cd-subq-abs-fad          $CB 'b[9] = (uint8_t)c->fad;' 'b[9] = (uint8_t)(c->fad + 1);'
brk cd-fid-off1              $CB 'return (int)(2 + fid - c->fs_first);' 'return (int)(3 + fid - c->fs_first);'
brk cd-fileinfo-swap         $CB 'b[10] = f->fn; b[11] = f->attr;' 'b[10] = f->attr; b[11] = f->fn;'
brk cd-fs-xa-attr            runtime/saturn/cdblock_fs.c 'f->attr = r[su + 4];' 'f->attr = r[su + 5];'
brk cd-read-file-no-fn       $CB 'if (fi->attr & 0x08) { f->fn = fi->fn; f->mode |= 0x01; }' ''
brk cd-play-count-off1       $CB 'f = n ? c->play_start + n - 1 : disc_end(d);' 'f = n ? c->play_start + n : disc_end(d);'
brk cd-no-repeats            $CB 'if (c->max_repeat == 0x0F || c->repeat < c->max_repeat) {' 'if (0) {'
brk cd-pend-not-set          $CB '    set_hirq(c, CD_PEND);
}' '}'
brk cd-track-start-pregap    $CB '*fad = end ? t->end - 1 : t->fad;' '*fad = end ? t->end - 1 : t->pregap_fad;'
brk cd-auth-value            $CB 'out[1] = (uint16_t)(sat ? 4 : 0);' 'out[1] = (uint16_t)(sat ? 2 : 0);'
brk cd-exts-not-fed          $CB '    exts[0] = c->audio_out[0];' '    exts[0] = 0;'
brk cd-irq-not-raised        runtime/saturn/saturn.c 'if (cd_take_edge(&s->st.cd)) scu_raise(&s->st.scu, SCU_CD);' 'cd_take_edge(&s->st.cd);'
brk cd-irq-not-scheduled     runtime/saturn/saturn.c '        t = min64(t, cd_time(s, cd_next(c)));' ''
brk cd-read-no-sync          runtime/saturn/saturn.c '    if (!CD_SEL(a)) return 0xFFFF;
    snd_sync(s, now(s));' '    if (!CD_SEL(a)) return 0xFFFF;'
brk cd-datatrns-address      runtime/saturn/saturn.c 'uint16_t v = CD_IS_REG(a) ? cd_read(&s->st.cd, s->disc, a & 0x3Fu) : cd_data_read(&s->st.cd);' 'uint16_t v = CD_IS_REG(a) || (a & 0x8000u) ? cd_read(&s->st.cd, s->disc, a & 0x3Fu) : cd_data_read(&s->st.cd);'
brk cd-hle-not-ready         runtime/hle/hle_bios.c '        cd_hle_ready(&s->st.cd, d);' ''
brk cd-expectation-changed   tests/cd/cd_files.s 'r9=3' 'r9=4'
brk frontend-cdaudio-changed ! 'python3 -I -c "p=\"tests/frontend/ref/cdaudio.wav\"; d=bytearray(open(p,\"rb\").read()); d[44+4*9000] ^= 1; open(p,\"wb\").write(d)"' ''
brk cd-test-file-removed     -                   tests/cd/cd_mode2.s ''

# ---- step 11: the Mac app (settings, backup RAM, menus, discs, the bundle) ----
ST=runtime/frontend/settings.c
FE=runtime/frontend/frontend.c
MK=scripts/mkapp.sh
brk set-default-scale        $ST '    s->scale = 3;' '    s->scale = 2;'
brk set-scale-zero-ok        $ST 'parse_int(v, 1, 8, &s->scale)' 'parse_int(v, 0, 8, &s->scale)'
brk set-volume-101-ok        $ST 'parse_int(v, 0, 100, &s->volume)' 'parse_int(v, 0, 101, &s->volume)'
brk set-key-prefix           $ST 'if (k == 5 && !strncmp(line, "scale", 5))' 'if (!strncmp(line, "scale", 5))'
brk set-trailing-junk        $ST 'if (end == v || *end || x < lo' 'if (end == v || x < lo'
brk set-mute-not-written     $ST 's->scale, s->fullscreen, s->volume, s->mute, s->rewind' 's->scale, s->fullscreen, s->volume, 0, s->rewind'
brk write-no-rename          $ST 'if (bad || rename(tmp, path)) { remove(tmp); return -1; }' 'if (bad) { remove(tmp); return -1; }'
brk bup-name-unclean         $ST "if (isalnum((unsigned char)*in) || *in == '-' || *in == '_') out[o++] = *in;" "if (*in != ' ') out[o++] = *in;"
brk bup-format-3-headers     $ST 'for (int i = 0; i < 4; i++) memcpy(buf + 16 * i, magic, 16);' 'for (int i = 0; i < 3; i++) memcpy(buf + 16 * i, magic, 16);'
brk bup-format-text          $ST "'B','a','c','k','U','p'" "'B','a','c','k','u','p'"
brk bup-long-accepted        $ST 'if (n != FE_BACKUP_SIZE) { fe_backup_format(buf); return -1; }' 'if (n < FE_BACKUP_SIZE) { fe_backup_format(buf); return -1; }'
brk bup-missing-unformatted  $ST 'if (!f) { fe_backup_format(buf); return 1; }' 'if (!f) return 1;'
brk fe-bup-not-loaded        $FE 'if (fe_backup_load(S->st.backup, f->bup_path) < 0)' 'if (0)'
brk fe-bup-not-saved-at-end  $FE '    save_backup(f, 0);
    if (shot) {' '    if (shot) {'
brk fe-bup-never-saved       $FE 'if (!force && !memcmp(f->bup_saved, f->S->st.backup, FE_BACKUP_SIZE)) return;' 'if (!force) return;'
brk fe-bup-wrong-folder      $FE '"%sbackup/%s", f->prefs, name' '"%s%s", f->prefs, name'
brk fe-reset-no-save         $FE 'if (f->cur >= 0) { save_backup(f, 0); boot(f, f->cur); }' 'if (f->cur >= 0) { boot(f, f->cur); }'
brk fe-reset-ignored         $FE 'if (f->cur >= 0) { save_backup(f, 0); boot(f, f->cur); }' 'if (0) { save_backup(f, 0); boot(f, f->cur); }'
brk fe-mute-not-saved        $FE '    case FE_CMD_MUTE:
        set_volume(f, f->set.volume, !f->set.mute);' '    case FE_CMD_MUTE:
        f->set.mute = !f->set.mute; apply_volume(f);'
brk fe-scale-off1            $FE 'set_window(f, cmd - FE_CMD_SCALE1 + 1, f->set.fullscreen);' 'set_window(f, cmd - FE_CMD_SCALE1 + 2, f->set.fullscreen);'
brk fe-volume-step           $FE "set_volume(f, f->set.volume + (cmd == FE_CMD_VOL_UP ? 10 : -10), f->set.mute);" "set_volume(f, f->set.volume + (cmd == FE_CMD_VOL_UP ? 10 : -5), f->set.mute);"
brk fe-fullscreen-key        $FE '{ "View",  "Full Screen",  "Return", FE_MOD_CMD,' '{ "View",  "Full Screen",  "F", FE_MOD_CMD,'
brk fe-cmd-keys-reach-pads   $FE '                    break;                       /* keys with Cmd or Ctrl held do not reach the pads */' ''
brk fe-menu-item-missing     $FE '    { "Sound", "Volume Up",    "Up",   FE_MOD_CMD,                FE_CMD_VOL_UP },' ''
brk fe-drop-ignored          $FE 'snprintf(p, sizeof p, "%s", e.drop.data); pause_close(&f->pause); open_disc(f, p);' 'snprintf(p, sizeof p, "%s", e.drop.data); pause_close(&f->pause);'
brk fe-bad-disc-stops        $FE '        say(f, msg);
        return -1;' '        say(f, msg);
        f->booted = 0;
        return -1;'
brk fe-bundled-disc-missed   $FE '!strcasecmp(dot, ".cue") ? 0' '!strcasecmp(dot, ".cux") ? 0'
brk menu-up-key              runtime/frontend/menu_mac.m 'if (!strcmp(key, "Up")) c = NSUpArrowFunctionKey;' 'if (!strcmp(key, "Up")) c = NSDownArrowFunctionKey;'
brk menu-perform-noop        runtime/frontend/menu_mac.m '    SDL_PushEvent(&e);
}
@end' '}
@end'
brk app-not-recompiled       app/satapp.c '    s->d.run = runner;' ''
brk app-stats-wrong-cpu      app/satapp.c 'c ? "slave" : "master"' 'c ? "master" : "slave"'
brk mkapp-no-second-pass     $MK '-E "$W/log1.txt" -o "$W/pass2.c"' '-o "$W/pass2.c"'
brk mkapp-ships-pass1        $MK 'cp "$W/pass2" "$C/MacOS/$NAME"' 'cp "$W/pass1" "$C/MacOS/$NAME"'
brk mkapp-homebrew-rpath     $MK ' -delete_rpath "$sdl/lib"' ''
brk mkapp-sdl-not-rpath      $MK 'install_name_tool -change "$old" @rpath/libSDL3.0.dylib' 'install_name_tool -change "$old" "$old"'
brk mkapp-not-signed         $MK 'codesign --force --deep -s - "$APP"' 'true'
brk mkapp-doc-types          $MK '<array><string>cue</string><string>iso</string><string>bin</string></array>' '<array><string>cue</string></array>'
brk mkapp-cue-files-missed   $MK "s/^[[:space:]]*FILE[[:space:]]*" "s/^[[:space:]]*FILES[[:space:]]*"
brk mkapp-exe-name           $MK '<key>CFBundleExecutable</key>          <string>$NAME</string>' '<key>CFBundleExecutable</key>          <string>$NAME.bin</string>'
brk mkapp-no-icon            $MK '<key>CFBundleIconFile</key>            <string>AppIcon</string>' ''
brk app-settings-expected    tests/app/settings.txt 'volume=90' 'volume=80'
brk app-menu-expected        tests/app/menu.txt 'key=shift+cmd+m' 'key=cmd+m'
brk app-ref-changed          ! 'python3 -I scripts/png-poke.py tests/app/ref/demo2.png 100 200 000000' ''
brk app-demo-removed         -                   tests/app/demo.s ''

# ---- step 12: homebrew hardening ----
CDB=runtime/saturn/cdblock.c
V2R=runtime/saturn/vdp2_render.c
brk chguipr-old-address      runtime/hle/hle_bios.h '#define HLE_P_CHGUIPR    0x06000280u' '#define HLE_P_CHGUIPR    0x06000338u'
brk cd-mirror-unmapped       runtime/saturn/saturn.c '#define CD_SEL(a)     (((a) & 0x7000u) == 0)' '#define CD_SEL(a)     (((a) & 0x7000u) == 0 && ((a) & 0x88000u) != 0x88000u)'
brk cd-sel-bit12             runtime/saturn/saturn.c '#define CD_SEL(a)     (((a) & 0x7000u) == 0)' '#define CD_SEL(a)     (((a) & 0x6000u) == 0)'
brk cd-32bit-both-halves     runtime/saturn/saturn.c 'if (a & 0x80000u) { uint32_t v = rd16(x, a); return (v << 16) | v; }' ''
brk cd-data-cr1-flags        $CDB '    resp_status(c, d, 0, out);
    out[0] &= 0xFF00u;
}' '    resp_status(c, d, 0, out);
}'
brk cd-filter-conn-cr1       $CDB 'case 0x47: out[0] &= 0xFF00u;' 'case 0x47:'
brk cd-hwinfo-version        $CDB 'out[3] = 0x0600;' 'out[3] = 0x0000;'
brk cd-session1-150          $CDB 'else if (lo == 1) { out[2] = 0x0100; out[3] = 0; }' 'else if (lo == 1) { out[2] = 0x0100; out[3] = 0x0096; }'
brk cd-dchg-kept             $CDB 'c->hirq &= (uint16_t)~CD_DCHG;' ''
brk ip-min-flat              runtime/disc/ip.c 'uint32_t min_size = 0xE00u + 0x20u * (areas ? areas : 1);' 'uint32_t min_size = 0x1000u;'
brk ip-areas-ignored         runtime/disc/ip.c 'uint32_t min_size = 0xE00u + 0x20u * (areas ? areas : 1);' 'uint32_t min_size = 0xE20u;'
brk smpc-direct-off          runtime/saturn/smpc.c 'case 0x75: return (s->iosel & 1u) ? smpc_pad_bus(s, 0) : s->pdr[0];' 'case 0x75: return s->pdr[0];'
brk smpc-direct-sel          runtime/saturn/smpc.c 'unsigned sel = (out >> 5) & 3u' 'unsigned sel = (out >> 5) & 1u'
brk smpc-direct-active-high  runtime/saturn/smpc.c 'uint8_t nib = (uint8_t)(~on & 0xFu);' 'uint8_t nib = (uint8_t)(on & 0xFu);'
brk smpc-direct-id-bits      runtime/saturn/smpc.c 'default: on = 3u | (pr & PAD_L ? 8u : 0); break;' 'default: on = (pr & PAD_L ? 8u : 0); break;'
brk smpc-nopad-pullup        runtime/saturn/smpc.c 'return (uint8_t)((out & dir) | (0x7Fu & ~dir));' 'return (uint8_t)((out & dir) | (0x60u & ~dir));'
brk sprite-hires-word        $V2R 'unsigned wx = sp->hires ? x >> 1 : x;' 'unsigned wx = x;'
brk sprite-hires-8bit-byte   $V2R 'v = sp->bpp8 ? w[sp->hires ? (x & 1u) : 0u]' 'v = sp->bpp8 ? w[0]'
brk dd-height                $V2R '    if (dd) h *= 2;' ''
brk dd-window-bit0           $V2R 'unsigned wy = w->dd ? y & ~1u : y,' 'unsigned wy = y,'
brk dd-sprite-field-line     $V2R 'vals[0] = sprite_value(&sp, x, dd ? y >> 1 : y);' 'vals[0] = sprite_value(&sp, x, y);'
brk odd-not-toggled          runtime/saturn/vdp2.c '        v->odd ^= 1u;' ''
brk odd-field-length         runtime/saturn/vdp2.c '        if (v->odd) v->lines--;' ''
brk vcnt-dd-plain            runtime/saturn/vdp2.c 'v->vcnt = (uint16_t)((v->dd ? (l << 1) | (v->odd ^ 1u) : l) & 0x3FFu);' 'v->vcnt = (uint16_t)(l & 0x3FFu);'
brk vcnt-dd-field-bit        runtime/saturn/vdp2.c '(v->odd ^ 1u)' 'v->odd'
brk tvstat-odd-fixed         runtime/saturn/vdp2.c '(v->odd ? 2u : 0u)' '2u'
brk die-ignored              runtime/saturn/vdp1_draw.c 'if (v->fbcr & 8u) {' 'if (0) {'
brk die-dil-bit              runtime/saturn/vdp1_draw.c 'if ((y & 1) != (int32_t)((v->fbcr >> 2) & 1u)) return;' 'if ((y & 1) != (int32_t)((v->fbcr >> 3) & 1u)) return;'
brk die-row-full             runtime/saturn/vdp1_draw.c '        row = y >> 1;' ''

# ---- step 13: save states, rewind, pause menu, controllers, launcher ----
FEC=runtime/frontend/frontend.c
brk state-host-not-kept      runtime/saturn/state.c '    host_put(s, &h);
    saturn_set_cart' '    saturn_set_cart'
brk state-gen-not-bumped     runtime/saturn/state.c '    h.code_gen++;' ''
brk state-disc-unchecked     runtime/saturn/state.c 'if (memcmp(h + 16, want + 16, 24))' 'if (0)'
brk state-version-unchecked  runtime/saturn/state.c 'if (!old && (ver != STATE_VERSION || size != sizeof *s)) {' 'if (0) {'
brk state-sum-unchecked      runtime/saturn/state.c ' ||
        (uint32_t)adler32(adler32(0, NULL, 0), raw, (uInt)n) != sum' ''
brk rewind-unpack-skip       runtime/frontend/rewind.c '        i += zeros;' '        i += zeros + 1;'
brk rewind-pack-lone-zero    runtime/frontend/rewind.c '(x[i] != y[i] || (i + 1 < n && x[i + 1] != y[i + 1]))' '(x[i] != y[i])'
brk rewind-cap-ignored       runtime/frontend/rewind.c '    while (r->bytes > r->max_bytes && r->ndelta > 1) drop_oldest(r);' ''
brk rewind-back-no-pop       runtime/frontend/rewind.c '    r->ndelta--;
    r->count--;
    memcpy(out, r->head, r->size);' '    memcpy(out, r->head, r->size);'
brk rewind-every-frame       $FEC '#define REWIND_EVERY   2' '#define REWIND_EVERY   1'
brk rewind-setting-ignored   $FEC 'if (want_rw && f->set.rewind && f->rw) {' 'if (want_rw && f->rw) {'
brk fast-one-frame           $FEC '#define FAST_FRAMES    4' '#define FAST_FRAMES    1'
brk pause-runs-machine       $FEC '        if (f->booted && !f->pause.open) {' '        if (f->booted) {'
brk pause-back-button        runtime/frontend/pads.c 'if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_BACK) || SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_GUIDE)) x |= PX_MENU;' ''
brk rewind-l3                runtime/frontend/pads.c 'if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_LEFT_STICK)) x |= PX_REWIND;' ''
brk slot-key-ctrl            $FEC '{ "State", "Slot 3",       "3",    FE_MOD_CTRL,' '{ "State", "Slot 3",       "3",    FE_MOD_CMD,'
brk state-path-slot          $FEC '"slot%d.state", slot);' '"slot%d.state", 1);'
brk load-empty-boots         $FEC '    if (state_load_file(f->S, p, f->ip.product, f->ip.version, err, sizeof err)) {' '    if (state_load_file(f->S, p, f->ip.product, f->ip.version, err, sizeof err) && (boot(f, f->cur), 1)) {'
brk pads-old-player          runtime/frontend/pads.c 'if (!p->slot[i].g && !strcmp(p->last_key[i], key)) { pl = i; break; }' ''
brk pause-save-row           runtime/frontend/pause.c 'case R_SAVE:   p->open = 0; return PA_SAVE;' 'case R_SAVE:   p->open = 0; return PA_LOAD;'
brk pause-wrap               runtime/frontend/pause.c 'p->sel = (p->sel + n - 1) % n;' 'if (p->sel) p->sel--;'
brk pause-quit-shown         runtime/frontend/pause.c 'return in->can_quit ? R_COUNT : R_COUNT - 1;' 'return R_COUNT;'
brk font-glyph-k             runtime/frontend/font.c '    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 },' '    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x10 },'
brk overlay-hires-scale      runtime/frontend/overlay.c 'o->sx = w >= 640 ? 2 : 1;' 'o->sx = 1;'
brk lib-order                launcher/library.c 'if (kx != ky) return kx > ky ? -1 : 1;' 'if (kx != ky) return kx < ky ? -1 : 1;'
brk lib-same-disc-renamed    launcher/library.c 'if (disc && !strcmp(l->games[i].disc, disc)) { snprintf(out, len, "%s", cand); return; }' ''
brk lib-name-case            launcher/library.c 'buf[n++] = (char)(c == w ? toupper((unsigned char)*c) : tolower((unsigned char)*c));' 'buf[n++] = *c;'
brk lib-remove-anywhere      launcher/library.c 'if (!strstr(g->dir, "/Games/") || strstr(g->dir, "/../")) return -1;' ''
brk layout-tv-moved          launcher/layout.h '#define TV_X 188' '#define TV_X 189'
brk layout-case-led          launcher/layout.h '#define CONSOLE_LED_X 226' '#define CONSOLE_LED_X 225'
brk launcher-tv-text         launcher/launcher.c '"DISC HERE TO"' '"DISC HERE"'
brk launcher-drag-ignored    launcher/launcher.c '            if (drags[i].frame == fr) { l->dragging = 1; l->hover_tv = 1; }' ''
brk launcher-no-cover        scripts/mkapp.sh '    ${COVER:+--screenshot "$COVER"} "$DISC" \' '    "$DISC" \'
brk launcher-kit-no-runtime  scripts/mklauncher.sh 'for d in runtime recomp app tools; do' 'for d in recomp app tools; do'
brk launcher-no-icon         scripts/mklauncher.sh 'cp launcher/AppIcon.icns "$C/Resources/"' 'true'
brk launcher-kit-no-sdl      scripts/mklauncher.sh 'cp -RL "$sdl/include/SDL3" "$K/include/"' 'true'
brk mkapp-old-objs           scripts/mkapp.sh '    rm -f "$O"/*.o
' ''
brk launcher-no-install      launcher/build.c '    install(b);
    if (b->log)' '    if (b->log)'
brk launcher-delete-noconfirm launcher/launcher.c 'if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_Y) take_off(l);' ''
brk launcher-art-removed     -                   launcher/art/case.png ''
brk settings-rewind-default  runtime/frontend/settings.c '    s->rewind = 1;' '    s->rewind = 0;'
brk mkapp-objs-unquoted     scripts/mkapp.sh '"${objs[@]}" -lz' '${objs[*]} -lz'
brk smpc-status-sr-bit7     runtime/saturn/smpc.c 's->sr = (uint8_t)(0x4F | (more ? 0x20 : 0));' 's->sr = (uint8_t)(0xCF | (more ? 0x20 : 0));'
# ---- step 13b: the FPS box and the menu extras (plans/13b-extras.md) ----
brk fps-never-updates        $FEC '            else if (t >= f->fps_next) {' '            else if (0) {'
brk fps-colour-threshold     runtime/frontend/overlay.c 'if (fps * 10 >= target * 9) return OV_WHITE;' 'if (fps * 10 >= target * 8) return OV_WHITE;'
brk fps-setting-not-saved    runtime/frontend/settings.c 's->slot, s->fps,' 's->slot, 0,'
brk fps-key-ignored          $FEC 'if (e.key.scancode == SDL_SCANCODE_F && e.key.down' 'if (e.key.scancode == SDL_SCANCODE_G && e.key.down'
brk button-test-no-keyboard  $FEC 'pin.keyboard[0] |= kb[0];' 'pin.keyboard[0] = kb[0];'
brk all-keys-row-missing     runtime/frontend/pause.c '        case R_KEYS:   snprintf(buf, (size_t)len, "ALL KEYS"); break;' ''
brk window-row-swapped       runtime/frontend/pause.c 'return key == PK_LEFT ? PA_WIN_PREV : PA_WIN_NEXT;' 'return key == PK_LEFT ? PA_WIN_NEXT : PA_WIN_PREV;'

# ---- step 14: speed and black screens (plans/14-speed-black-screens.md) ----
brk vdp2line-cache-no-flip   runtime/saturn/vdp2_render.c 'cc->pal = pal; cc->hf = hf; cc->vf = vf;' 'cc->pal = pal; cc->hf = 0; cc->vf = vf;'
brk vdp2line-band-gap        runtime/saturn/vdp2_render.c 'unsigned y0 = (unsigned)i * per, y1 = y0 + per;' 'unsigned y0 = (unsigned)i * per, y1 = y0 + per - (i == 1);'
brk code-hit-first-word-only runtime/saturn/saturn.c 'return (p->watch[w0 >> 3] >> (w0 & 7)) & 1 || (p->watch[w1 >> 3] >> (w1 & 7)) & 1;' 'return (p->watch[w0 >> 3] >> (w0 & 7)) & 1;'
brk cache-gen-purge-missed   runtime/sh2/sh2_onchip.c 'static void purge(SH2Chip *ch, uint32_t a)
{
    ch->cache_gen++;' 'static void purge(SH2Chip *ch, uint32_t a)
{'
brk rc-table-wrong-slot      runtime/recomp/rc_runtime.c 'for (uint32_t h = rc_slot(pc) & rc_table_mask;; h = (h + 1) & rc_table_mask) {' 'for (uint32_t h = rc_slot(pc + 2) & rc_table_mask;; h = (h + 1) & rc_table_mask) {'
brk idle-skip-one-too-many   runtime/recomp/rc_runtime.c 'uint64_t k = (stop - c->cycles) / len;' 'uint64_t k = (stop - c->cycles) / len + 1;'
brk idle-loop-with-stores    recomp/sh2recomp.c '    case OP_MACL: case OP_MACW:
        return 1;' '        return 0;
    case OP_MACL: case OP_MACW:
        return 1;'
brk idle-ftcsr-never         runtime/sh2/sh2_onchip.c 'if ((a & 0x1FFu) != 0x11u) return 0;' 'if ((a & 0x1FFu) != 0x11u) return 0;
        return SH2_NEVER;'
brk idle-device-stable       runtime/saturn/saturn.c 'return k == SAT_RAM || k == SAT_ROM ? SH2_NEVER : 0;' 'return SH2_NEVER;'
brk bup-blocks-one-short     runtime/hle/hle_bup.c 'while ((BS - 4u) * k < HDR - 4u + 2u * k + n) k++;' 'while ((BS - 4u) * k < HDR - 4u + 2u * k + n - 60u) k++;'
brk bup-stat-datanum         runtime/hle/hle_bup.c 'WR32(o + 20, fb / need);' 'WR32(o + 20, fb);'
brk bup-weekday              runtime/hle/hle_bup.c '(days + 2u) % 7u' '(days + 3u) % 7u'
brk bup-init-not-provided    runtime/hle/hle_bios.c '{ 0x06000358u, HT_BUP + BUP_INIT },' '{ 0x06000358u, HT_UNSUPPORTED },'
brk report-dark-threshold    runtime/saturn/report.h '#define REPORT_DARK_FRAMES(pal) ((pal) ? 500u : 600u)' '#define REPORT_DARK_FRAMES(pal) ((pal) ? 500u : 500u)'
brk report-cd-not-counted    runtime/saturn/cdblock.c '        c->rejects++;' ''
brk report-halt-not-seen     runtime/saturn/report.c 'return cpu_on(s, c) && (s->d.chip[c].cpu.pc & 0x1FFFFFFFu) == HLE_TRAP(HT_HALT);' 'return 0;'
brk report-bios-slot         runtime/saturn/report.c 'uint32_t v = peek32(s, (a & ~3u) + 4 + (op & 0xFFu) * 4);' 'uint32_t v = peek32(s, a + 4 + (op & 0xFFu) * 4);'

# ---- step 15: stress programs, --profile, INT %, the two slowdowns ----
brk rc-check-state-shared    runtime/recomp/rc_runtime.c 'int u = st->cpu & 1;' 'int u = 0;'
brk rc-note-duplicates       runtime/recomp/rc_runtime.c 'if (list[e - 1] == pc) return;' ''
brk rc-note-every-address    runtime/recomp/rc_runtime.c 'if (c->pc != st->last_interp + 2) {' 'if (1) {'
brk int-cycles-not-counted   runtime/recomp/rc_runtime.c 'st->interp_cycles += c->cycles - c0;' '(void)c0;'
brk int-share-not-shown      runtime/frontend/frontend.c 'f->int_pct = hooks->int_share ? hooks->int_share(hooks->ctx) : -1;' 'f->int_pct = -1;'
brk int-text-missing         runtime/frontend/overlay.c 'int_pct >= 0 && o > 0' 'int_pct >= 200 && o > 0'
brk profile-time-lost        runtime/util/prof.h 'p->t[old] += n - p->last;' ''
brk profile-vdp1-not-split   runtime/saturn/vdp1.c 'int pv = prof_to(PROF_VDP1);' 'int pv = prof_to(PROF_SCHED);'
brk stress-picture-changed   tests/stress/gen.py 'mov     #37,r1' 'mov     #39,r1'

# ---- step 16: movies and pictures (plans/16-record-screenshots.md) ----
REC=runtime/frontend/record_mac.m
brk record-drops-a-frame     $REC '    if (!writer || !w || !h) return;' '    static long long seen;
    if (!writer || !w || !h || seen++ == 7) return;'
brk record-mac-clock         $REC '    it->at = llroundl(vtime * VIDEO_TS);' '    static double t0;
    if (!t0) t0 = CFAbsoluteTimeGetCurrent();
    it->at = (long long)((CFAbsoluteTimeGetCurrent() - t0) * VIDEO_TS);'
brk record-drops-sound       $REC '    if (!writer || n <= 0) return;' '    static int seen;
    if (!writer || n <= 0 || seen++ == 5) return;'
brk record-red-blue-swapped  $REC 'for (int x = 0; x < ow; x++) row[ox + x] = src[xmap[x]] | 0xFF000000u;' 'for (int x = 0; x < ow; x++) { uint32_t c = src[xmap[x]]; row[ox + x] = ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu) | 0xFF000000u; }'
brk record-rec-in-movie      $FEC '    record_frame(f->S->frame.px, f->S->frame.w, f->S->frame.h, frame_seconds(f->S));' '    { Ov o; ov_init(&o, f->S->frame.px, (int)f->S->frame.w, (int)f->S->frame.h, (int)f->S->frame.w); draw_rec(&o, 6, 0); }
    record_frame(f->S->frame.px, f->S->frame.w, f->S->frame.h, frame_seconds(f->S));'
brk picture-after-menu       $FEC 'png_write(p, f->S->frame.px, f->S->frame.w, f->S->frame.h)' 'png_write(p, f->ui, f->S->frame.w, f->S->frame.h)'
brk picture-overwrites       $FEC '        if (stat(out, &st) != 0) return 0;' '        (void)st;
        return 0;'
brk movie-not-finished-on-quit $FEC '    rec_stop(f, 0);                  /* the movie is finished on every way out: Esc, quit, close, Ctrl+C */' ''
brk movie-skips-fast-forward $FEC 'if (S->st.vdp2.frames != f0) rec_game_frame(f, au0);' 'if (S->st.vdp2.frames != f0 && !f->fast) rec_game_frame(f, au0);'
brk movie-restarts-on-load   $FEC '    f->finished = 0;
    if (f->rw) rewind_clear(f->rw);
    snprintf(msg, sizeof msg, "LOADED SLOT %d", f->set.slot);' '    f->finished = 0;
    if (f->rw) rewind_clear(f->rw);
    if (record_active()) { record_stop(); record_start(f->rec_path); }
    snprintf(msg, sizeof msg, "LOADED SLOT %d", f->set.slot);'

# ---- step 17: hardware waits (tests/waits/, report "WAITS ON") ----
brk mpeg-auth-no-mped      runtime/saturn/cdblock.c 'resp_status(c, d, 0, out);
            flags |= CD_MPED;' 'resp_status(c, d, 0, out);'
brk mpeg-e1-says-4         runtime/saturn/cdblock.c 'if (in[1] != 0) { out[1] = 0; out[2] = out[3] = 0; break; }' 'if (in[1] != 0) { out[1] = 4; out[2] = out[3] = 0; break; }'
brk mpeg-cmd-no-mpcm       runtime/saturn/cdblock.c '            flags |= CD_MPCM;' ''
brk nmireq-no-nmi          runtime/saturn/smpc.c 'case SMPC_NMIREQ:  s->nmi_req = 1; act |= SMPC_ACT_NMI; break;' 'case SMPC_NMIREQ:  s->nmi_req = 1; break;'
brk ckchg-no-nmi           runtime/saturn/smpc.c 'SMPC_ACT_CLOCK | SMPC_ACT_NMI;' 'SMPC_ACT_CLOCK;'
brk ckchg-no-reset         runtime/saturn/smpc.c 'SMPC_ACT_CLOCK | SMPC_ACT_NMI;' 'SMPC_ACT_NMI;'
brk chgsysck-only-noted    runtime/hle/hle_bios.c '        WR8(SMPC_COMREG, c->r[4] & 1 ? SMPC_CKCHG352 : SMPC_CKCHG320);' '        WR8(SMPC_COMREG, SMPC_CKCHG320);'
brk chgsysck-nmi-kept      runtime/hle/hle_bios.c '        WR32(c->vbr + 4 * SH2_VEC_NMI, RD32(CT(HLE_V_CLK_NMI)));' ''
brk chgsysck-mask-lost     runtime/hle/hle_bios.c '        WR32(SCU_IMS, mask);
        if (!(mask' '        if (!(mask'
brk ckchg-sound-from-zero  runtime/saturn/saturn.c '    sound_start(&st->snd, t, snd_hz(s));   /* its' '    /* its'
brk old-state-slow-clock   runtime/hle/hle_bios.c 's->st.smpc.dotsel = 1;' '(void)s;'
brk nmi-mask-level-15      runtime/sh2/sh2.c '((level > 15u ? 15u : level) << 4)' '((level > 15u ? 14u : level) << 4)'
brk nmi-pending-stays      runtime/sh2/sh2_onchip.c '        ch->st.icr &= (uint16_t)~ICR_NMI_PENDING;' ''
brk dsta-always-zero       runtime/saturn/scu.c '            if (on[l]) v |= 0x10u << (4 * l);' ''
brk bios-210-unsupported   runtime/hle/hle_bios.c '{ 0x06000210u, HT_RETURN }' '{ 0x06000210u, HT_UNSUPPORTED }'
brk bios-274-unsupported   runtime/hle/hle_bios.c '{ 0x06000274u, HT_RETURN }' '{ 0x06000274u, HT_UNSUPPORTED }'
brk input-capture-no-op      runtime/sh2/sh2_onchip.c '    ch->st.ftcsr |= FT_ICF;
    ch->st.ftcsr_new' '    ch->st.ftcsr_new'
brk scsp-cause-no-mcipd    runtime/saturn/scsp.c '    s->mcipd |= (uint16_t)(1u << bit);
}' '}'
brk vdp1-never-cef         runtime/saturn/vdp1.c 'if (v->busy && t >= v->end) e |= 2u;' 'if (0 && v->busy && t >= v->end) e |= 2u;'
brk dma-ends-early         runtime/saturn/scu_dma.c 'else d->end = t + cost;' 'else d->end = t + 1;'
brk slave-never-wakes      runtime/saturn/smpc.c 'case SMPC_SSHON:  s->slave_on = 1; act |= SMPC_ACT_SLAVE_ON; break;' 'case SMPC_SSHON:  s->slave_on = 1; break;'
brk old-state-not-upgraded $FEC '    hle_upgrade_state(f->S);
' ''
brk report-wrong-bit-name  runtime/saturn/report.c '"MPED", "MPCM", "MPST" } },' '"MPED", "MPCM", "MPSX" } },'
brk report-wait-text-off   runtime/saturn/report.c '        snprintf(sb, sizeof sb, "%s", ws);' ''
brk report-no-wait-line    runtime/saturn/report.c 'fprintf(f, "  it waits for %s\n", wl);' '(void)0;'
brk waits-test-dropped     tests/waits/gen.py '"onchip", "bios", "startup"]' '"onchip", "startup"]'

# ---- step 18: accuracy and timing (tests/accuracy/, acctest) ----
brk mem-no-waits           runtime/saturn/saturn.c '    s->bus.wait = wait;
' ''
brk mem-hwram-read-free    runtime/saturn/saturn.c 'return write ? SH2_WAIT(0, 2) : 7u;' 'return write ? SH2_WAIT(0, 2) : 0u;'
brk mem-bbus-no-buffer     runtime/sh2/sh2_onchip.c '    if (busy) *(' '    if (0 && busy) *('
brk mem-line-fill-free     runtime/sh2/sh2_onchip.c 'uint64_t cost = ext_cost(ch, a & ~15u, 4, 0, 3);' 'uint64_t cost = 0;'
brk divu-instant             runtime/sh2/sh2_onchip.c 's->div_end = now + div32(s, v);' 'div32(s, v);'
brk load-use-recomp-only   recomp/sh2recomp.c '    emit_load_use(in, op);
    emit_body(in, op, a);' '    emit_body(in, op, a);'
brk load-use-gone          runtime/sh2/sh2_isa.h '        return sh2_n(op);
    case OP_MOVB_L4' '        return -1;
    case OP_MOVB_L4'
brk vdp1-msb-free          runtime/saturn/vdp1_draw.c '        c->dots += VDP1_CYCLES_RMW - VDP1_CYCLES_DOT;
        out = (uint16_t)(old | 0x8000u);' '        out = (uint16_t)(old | 0x8000u);'
brk v1-no-line-skip        runtime/saturn/vdp1_draw.c '    if (c->preclip) {' '    if (0) {'
brk v1-no-line-cut         runtime/saturn/vdp1_draw.c '        else if (entered) break;
' ''
brk v1-no-backwards        runtime/saturn/vdp1_draw.c 'rev = y0 == y1 && ' 'rev = 0 && '
brk v1-window-system-only  runtime/saturn/vdp1_draw.c '    if (c->clip_on && !c->clip_out) { c->rx1' '    if (0) { c->rx1'
brk v1-corners-11-bit       runtime/saturn/vdp1_draw.c '{ return ((v & 0x1FFF) ^ 0x1000) - 0x1000; }' '{ return ((v & 0x7FF) ^ 0x400) - 0x400; }'
brk v1-short-list-limit    runtime/saturn/vdp1.h '#define VDP1_MAX_WORK       4000000u' '#define VDP1_MAX_WORK       1000000u'
brk vdp1-no-line-cost      runtime/saturn/vdp1_draw.c '        c->work += c->line_cost;' ''
brk smpc-setsmem-short     runtime/saturn/smpc.c '    case SMPC_SETSMEM: clk = SMPC_CLK_SETSMEM; break;' ''
brk sound-dma-fast         runtime/saturn/scu_dma.c 'return (uint64_t)SCU_DMA_SOUND_WORD_CYCLES * ((n + 1u) / 2u);' 'return (uint64_t)SCU_DMA_LONG_CYCLES * longs;'
brk vbout-at-line-0        runtime/saturn/vdp2.c 'if (v->line == v->lines - 1u) act |= VDP2_ACT_VBLANK_OUT;' 'if (v->line == 0) act |= VDP2_ACT_VBLANK_OUT;'
brk vcnt-no-jump           runtime/saturn/vdp2.c 'return v->line >= vs ?' 'return v->line >= vs + 1000u ?'
brk state-v1-not-upgraded  runtime/saturn/state.c 'int old = ver >= 1u && ver < STATE_VERSION && size == old_size(ver);' 'int old = ver >= 2u && ver < STATE_VERSION && size == old_size(ver);'
brk accuracy-prog-dropped  tests/accuracy/gen.py '"vdp1": vdp1, ' ''
brk state-v2-not-upgraded  runtime/saturn/state.c 'int old = ver >= 1u && ver < STATE_VERSION && size == old_size(ver);' 'int old = ver >= 1u && ver < 2u && size == old_size(ver);'
brk fetch-free             runtime/sh2/sh2_onchip.c '    ch->bus.ifetch = chip_ifetch;' '    ch->bus.ifetch = NULL;'
brk fetch-line-check-only  runtime/sh2/sh2.h 'if ((pc & c->fetch_mask) != c->fetch_unit' 'if ((pc & ~15u) != c->fetch_unit'
brk fetch-recomp-only      runtime/recomp/rc_runtime.h '#define RC_IFETCH(pc_) sh2_ifetch(c, (pc_))' '#define RC_IFETCH(pc_) ((void)(pc_))'
brk m68k-dbra-fast         runtime/m68k/m68k.c '            x->cyc += 10;
            return;
        }
        NEED(C_DATAALT);' '            x->cyc += 8;
            return;
        }
        NEED(C_DATAALT);'
brk irq-entry-short        runtime/sh2/sh2.h '#define SH2_IRQ_CYCLES 13' '#define SH2_IRQ_CYCLES 6'
brk ccr-purge-ignored      runtime/sh2/sh2_onchip.c '        memset(s->valid, 0, sizeof s->valid);
        memset(s->lru, 0, sizeof s->lru);' '        memset(s->lru, 0, sizeof s->lru);'

# ---- step 19: buttons, the picture in the window, filters (plans/19-polish.md) ----
PMC=runtime/frontend/padmap.c
VID=runtime/frontend/video.c
brk remap-wrong-game       $FEC 'return game_file(f, "buttons.txt", p, sizeof p) ? 0 : write_buttons(f, p);' 'snprintf(p, sizeof p, "%sstates/T-00001_V1000.buttons.txt", f->prefs); return write_buttons(f, p);'
brk remap-two-on-one-key   $PMC '            *other = *mine;
' ''
brk remap-esc-taken        $PMC 'case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_TAB:' 'case SDL_SCANCODE_TAB:'
brk remap-esc-no-cancel    $FEC 'if (e.key.scancode == SDL_SCANCODE_ESCAPE) { f->pause.wait = 0;' 'if (0) { f->pause.wait = 0;'
brk remap-bad-file-used    $PMC 'if (source_ok(&r, s)) memcpy' 'memcpy'
brk remap-all-games-unread $FEC '    if (f->shared[0]) {
        snprintf' '    if (0) {
        snprintf'
brk remap-reset-noop       $FEC '    padlayout_default(&f->map);
    snprintf(f->pause.note' '    snprintf(f->pause.note'
brk remap-menu-moves       runtime/frontend/pause.c '    if (p->wait) return PA_NONE;             /* the front end has the keys (plans/19) */
' ''
brk remap-menu-remapped    $FEC 'uint16_t pall = (uint16_t)(pads_bits(&f->pads, 0) | pads_bits(&f->pads, 1));' 'uint16_t pall = (uint16_t)(pb[0] | pb[1]);'
brk remap-port2-empty      $FEC 'f->pads.slot[1].g != NULL || has_keys2, (uint16_t)' 'f->pads.slot[1].g != NULL, (uint16_t)'
brk all-keys-built-in      runtime/frontend/pause.c 'join(in->map[col == 1 ? PM_KEYS1 : PM_PAD1],' 'join(in->map[PM_PAD1],'
brk video-sharp-stretched  $VID '        r.w = vw * k;' '        r.w = ow;'
brk video-fill-no-shape    $VID '} else if (scaling == VID_FILL) {' '} else if (0) {'
brk video-interlace-narrow $VID '*lh = h >= 400 ? h / 2 : h;' '*lh = h;'
brk video-fill-blurry      $VID '    return (size + dots - 1) / dots;' '    return 1;'
brk video-setting-lost     runtime/frontend/settings.c 's->scaling, s->shape, s->filter, s->polygons);' 's->scaling, s->shape, 0, s->polygons);'
brk filter-in-picture      $FEC '    if (f->set.filter != VID_NO_FILTER) filter(f, pic, psrc, dst, r, w, h);
' '    if (f->set.filter != VID_NO_FILTER) filter(f, pic, psrc, dst, r, w, h);
    if (f->set.filter != VID_NO_FILTER) for (int i = 0; i < w; i++) f->S->frame.px[2 * w + i] = 0;
'
brk filter-in-movie        $FEC '    record_frame(f->S->frame.px, f->S->frame.w, f->S->frame.h, frame_seconds(f->S));' '    if (f->set.filter) for (unsigned i = 0; i < f->S->frame.w * f->S->frame.h / 2; i++) f->S->frame.px[i] &= 0x7F7F7F;
    record_frame(f->S->frame.px, f->S->frame.w, f->S->frame.h, frame_seconds(f->S));'
brk filter-over-menu       $FEC 'if (ui && (large || f->set.filter != VID_NO_FILTER) &&' 'if (0 &&'
brk filter-gap-too-wide    $VID 'n + 2.0 / 3' 'n + 1.0 / 3'
brk filter-no-mask         $VID 'filter == VID_CRT ? mask[x % 3] : plain' 'plain'

# ---- step 20 (plans/20-outside-tests.md) ----
brk fill-jagged            $FEC 'SDL_SetTextureScaleMode(f->step, SDL_SCALEMODE_LINEAR);' 'SDL_SetTextureScaleMode(f->step, SDL_SCALEMODE_NEAREST);'
brk fill-blurry            $FEC 'int kx = vid_presteps(pw, r.w), ky = vid_presteps(ph, r.h);
        if ((kx > 1 || ky > 1 ||' 'int kx = 1, ky = 1;
        if ((1 ||'
brk smpc-queue-lost            runtime/saturn/smpc.c '    if (s->queued) { s->queued = 0; start_command(s, t); }' '    s->queued = 0;'
brk smpc-vblank-no-stop        runtime/saturn/smpc.c '    else if (s->phase == 2) stop_intback(s, t);' ''
brk smpc-vblank-status-lost    runtime/saturn/smpc.c '    if (s->phase == 1) s->vblank_in = 1;
    else if' '    if'
brk divu-copies-live           runtime/sh2/sh2_onchip.c '        default:   return s->dvdntl_copy;' '        default:   return s->dvdntl;'
brk divu-no-partial            runtime/sh2/sh2_onchip.c '    uint64_t part = div_steps3(n, s->dvsr);' '    uint64_t part = n;'
brk divu-ovfie-saturates       runtime/sh2/sh2_onchip.c '(s->dvcr & DV_OVFIE) ? (uint32_t)part : sat' sat
brk flags-unread-ftcsr         runtime/sh2/sh2_onchip.c '(s->ftcsr & (v | s->ftcsr_new) & 0x8E)' '(s->ftcsr & v & 0x8E)'
brk flags-unread-wtcsr         runtime/sh2/sh2_onchip.c '(s->wtcsr & (lo | s->wtcsr_new) & WT_OVF)' '(s->wtcsr & lo & WT_OVF)'
brk flags-unread-te            runtime/sh2/sh2_onchip.c '(s->dma[i].chcr & (v | (s->te_new >> i & 1u) << 1) & CH_TE)' '(s->dma[i].chcr & v & CH_TE)'
brk slave-no-lines             runtime/saturn/saturn.c '    sh2chip_set_irl(&s->d.chip[1], v->line >= v->shown ? SLAVE_VBLANK : v->hblank ? SLAVE_HBLANK : 0, 0);' ''
brk slave-vectors-in-master    runtime/hle/hle_bios.c 'WR32((to_slave ? CT(HLE_VEC_SLAVE) : c->vbr) + 4 * n, v);' 'WR32(c->vbr + 4 * n, v);'
brk dsp-all-at-once            $SP 'while (!ended && d->run_t + SCU_DSP_STEP_CYCLES <= t) {' 'while (!ended && (d->run_t + SCU_DSP_STEP_CYCLES <= t || d->steps < 1000)) {'
brk dsp-no-pause               $SU '    if (v & 0x2000000u) { d->paused = 1; d->end = SCU_NEVER; }                  /* EP */
    else if' '    if'
brk dsp-read-add-1             $SP '(1u << code) & ~1u : (code & 2u) ? 4u : 0u;' '(1u << code) & ~1u : code ? 4u : 0u;'
brk dsp-bbus-read-stays        $SP 'a += bus == SCU_BUS_B ? 4u : add;' 'a += add;'
brk dsp-pdma-at-0              $SP 'd->prog[d->pc++] = d->pdma[i & 0xFFu];' 'd->prog[i] = d->pdma[i & 0xFFu];'
brk dsp-lop-in-loop            $SP '    if (!looped || d->lop == 0xFFFu) d->lop' '    d->lop'
brk dma-bbus-add0-stays        $SD 'if (radd || scu_bus_of(r) == SCU_BUS_B) {' 'if (radd) {'
brk cd-data-flag-always        $CB '    c->is_data = 0;         /* until a data sector is played (plans/20) */
' ''
brk cd-filter-unnamed          $CB 'out[2] = (uint16_t)(hi3 << 8 | f->fn);' 'out[2] = f->fn;'
brk cd-mode-masked             $CB 'f->mode = lo & 0x7F;' 'f->mode = lo & 0x5F;'
brk cd-no-directory-read       $CB 'if (busy_drive || hi3 >= CD_SELECTORS || e < 0) {' 'if (busy_drive || hi3 >= CD_SELECTORS || e < 0 || (c->fs[e].attr & 0x82)) {'
brk cram-byte-dropped          runtime/saturn/saturn.c '        p->mem[o] = v;
        if (o < 0x800u' '        return;
        if (o < 0x800u'
brk cram-byte-no-mirror        runtime/saturn/saturn.c '        if (o < 0x800u && !(s->st.vdp2_regs[0x00E] & 0x30u)) p->mem[o + 0x800u] = v;
' ''
brk vram-timing-on             $VR 'int vdp2_vram_access = 0;' 'int vdp2_vram_access = 1;'
brk vram-timing-names          $VR '        if ((L->no_pn >> bank_of(ea)) & 1u) pnv = 0;
' ''
brk vram-timing-hires          $VR '(R(s, 0x000) & 6u) ? 4 : 8' 8
brk vram-timing-banks          $VR 'return bank & (2u | ((R(s, 0x00E) >> (8 + (bank >> 1))) & 1u));' 'return bank;'
brk vram-timing-rbg0-shares    $VR '((bgon & 0x10u) && rot_use)' 0
brk vram-timing-coef           $VR '!((s->coef_ok >> bank_of(a)) & 1u) ? 0 : ' ''
brk vram-timing-vcs            $VR '    if (L->vcs && !has_slot(s, bank_of(vcs_addr), 12u + id)) L->vcs = 0;   /* reads 0: no scroll */
' ''
brk vram-timing-no-option      $FEC 'if (!strcmp(argv[a], "--vram-timing")) vdp2_vram_access = 1;' 'if (!strcmp(argv[a], "--vram-timing")) vdp2_vram_access = 0;'
brk state-v3-not-upgraded      runtime/saturn/state.c 'int old = ver >= 1u && ver < STATE_VERSION && size == old_size(ver);' 'int old = ver >= 1u && ver < 3u && size == old_size(ver);'
brk dma-step2-contiguous       $SD '} else if (scu_bus_of(w) == SCU_BUS_C && wa != 4) {' '} else if (0) {'

# ---- step 23 (plans/23-game-survey.md) ----
brk smpc-pads-in-vblank        runtime/saturn/smpc.c '    if (s->vblank) { s->done_at = SMPC_NEVER; return; }
' ''
brk smpc-pads-never            runtime/saturn/smpc.c 's->phase == 2 && !s->waiting) read_pads(s, t);' 's->phase == 2 && !s->waiting) return;'
brk smpc-opt-ignored           runtime/saturn/smpc.c '    if (s->opt == 2 && !(s->ireg[1] & 2u) && wait > 0) t += (uint32_t)wait;
' ''
brk smpc-opt-always            runtime/saturn/smpc.c 's->opt == 2 && !(s->ireg[1] & 2u)' 's->opt == 2'
brk smpc-opt-without-read      runtime/saturn/smpc.c 's->opt = s->opt == 1 && frame > early ? 2 : 0;' 's->opt = frame > early ? 2 : 0;'
brk cd-seek-old-position       $CB '    if (c->todo == CD_DO_SEEK) { c->fad = c->seek_target; c->report_valid = 1; }
' ''
brk cd-seek-answer-new         $CB '    /* c->fad moves to the target once the command has answered (exec) */' '    c->fad = target;'
brk cd-play-cuts-seek          $CB 'if (c->todo != CD_DO_SEEK) {     /* a seek on its way goes on */' 'if (1) {'
brk word-ccr-high-byte         runtime/sh2/sh2_onchip.c '    if (fe_byte_reg(off)) { fe_write8(ch, off, lo); return; }
' ''
brk word-ccr-read-low          runtime/sh2/sh2_onchip.c 'return off >= 0x92 ? (uint16_t)(v << 8 | v) : v;' 'return v;'
brk word-timer-neighbour       runtime/sh2/sh2_onchip.c 'return (off >= 0x10 && off < 0x1A) || off == 0x72 ||' 'return off == 0x72 ||'

OC=runtime/sh2/sh2_onchip.c; HB=runtime/hle/hle_bios.c; HU=runtime/hle/hle_bup.c
brk cue-far-name               runtime/disc/disc.c '            if (base) {' '            if (0) {'
brk cue-far-backslash          runtime/disc/disc.c "strrchr(written[k], '\\\\')" "strrchr(written[k], '|')"
brk boot-header-not-copied     $HB '    saturn_load(s, HLE_IP_COPY, ip_bytes, 0x100);
' ''
brk boot-startup-skipped       $HB 'm->pc = IP_LOAD_ADDR + 0xE00u;' ';'
brk boot-startup-no-return     $HB '    m->pr = ip->first_addr;
' ''
brk boot-vdp2-steps            $HB 's->st.vdp2_regs[step[i] + 1] = 1;' ';'
brk boot-uint-table-empty      $HB 'w32(s, HLE_UINT_TABLE + 4 * k, HLE_UINT_DUMMY);' ';'
brk boot-uint-dummy-code       $HB '    w32(s, HLE_UINT_DUMMY, 0x000B0009u);
    w32(s, HLE_P_IPROOM, HLE_IPROOM);
    /*' '    w32(s, HLE_P_IPROOM, HLE_IPROOM);
    /*'
brk boot-rom-picture-calls     $HB '    put32(&s->st.bios[0x5EC], HLE_TRAP(HT_RETURN));
' ''
brk old-state-tables-stay      $HB '    move_tables(s);
' ''
brk new-state-tables-move      $HB 'if (r32(s, HLE_P_BUPVECT) != 0x06000A40u) return;' ''
brk bup-table-stays            $HU '            WR32(HLE_P_BUPVECT, w);
' ''
brk bup-dir-missing-device     $HU 'if (!ok_dev) { c->r[0] = 0; return 0; }' 'if (!ok_dev) { c->r[0] = BUP_ERR_DEVICE; return 0; }'
brk cpu-dma-copies-at-end      $OC '        s->dma[i].start += due * cost;
        dma_copy(ch, i, due);' ''
brk cpu-dma-early-unit         $OC 'uint64_t due = (t - s->dma[i].start) / cost;' 'uint64_t due = (t - s->dma[i].start + cost - 1) / cost;'
brk cpu-dma-read-old           $OC '    DMA_NOW(ch);
    uint64_t c = ext_cost(ch, a, sz, 0, 0);' '    uint64_t c = ext_cost(ch, a, sz, 0, 0);'
brk cpu-dma-write-order        $OC '    DMA_NOW(ch);
    uint64_t c = ext_cost(ch, a, sz, 1, 0);' '    uint64_t c = ext_cost(ch, a, sz, 1, 0);'
brk m68k-reset-goes-on         $SN 'bus->reset_loop = 1;' 'bus->reset_loop = 0;'
brk v1-vbe-late                $V1 '    else if (v->vbe)' '    else if (v->tvmr & 8u)'
brk v1-vbe-stays               $V1 '    v->vbe = 0;
' ''
brk v1-vbe-no-limit            $V1 'vdp1_erase(st, v->vbe_time * 4u);' 'vdp1_erase(st, 0);'
brk v1-erase-line-time         $V1 '        left -= 8;
        for (int x = x1' '        for (int x = x1'
brk v1-rgb-clear-0-only        $VD ': t < 0x4000u; }' ': t == 0; }'
brk v1-rgb-end-7fff-only       $VD '(t & 0xC000u) == 0x4000u; }' 't == 0x7FFFu; }'
brk scu-dma-no-queue           $SD 'if (d->end != SCU_NEVER) { d->en |= SCU_EN_QUEUED; return; }' 'if (d->end != SCU_NEVER) return;'
brk scu-dma-queue-seen         $SU 'return d->en & ~SCU_EN_QUEUED;' 'return d->en;'
brk scu-dma-queue-forever      $SU '            s->dma[l].en &= ~SCU_EN_QUEUED;
' ''
brk scu-dma-bus-free           $SD '    if (!illegal && cbus)' '    if (0)'
brk scu-dma-bus-always         $SD '    if (!illegal && cbus)' '    if (!illegal)'
brk cart-number                $SS '? 0xFF5A : 0xFF5C' '? 0xFF5C : 0xFF5A'
brk cart-1m-one-block          $SS 'SAT_RAM, m + 0x80000u, 0x7FFFFu' 'SAT_RAM, m, 0x7FFFFu'
brk cart-no-wait               $SS '        return (5u + ((r >> 4) & 15u) + ((r >> (write ? 14 : 13)) & 1u)) << l;' '        return 0;'
brk cart-always-there          $FEC "f->cart = argv[a][0] == 'n' ? 0 :" "f->cart = argv[a][0] == 'n' ? 4 :"
brk cart-default-none          $FEC '    f->cart = 4;
' ''
brk state-v4-not-upgraded      runtime/saturn/state.c 'ver < STATE_VERSION && size == old_size(ver);' 'ver < 4u && size == old_size(ver);'
brk state-keeps-this-cart      runtime/saturn/state.c '    saturn_set_cart(s, s->st.cart); ' '    '
brk vcs-slots-ignored          $VR '        if (!on[i] || (found >> i & 1u)) continue;' '        if (!on[i]) continue;'
brk vcs-no-delay               $VR 'if (c <= (i ? 2u : x ? 1u : 2u)) now[i] = last[i];' 'now[i] = last[i];'
brk vcs-columns-fixed          $VR 'int vzoom = i < 2 && ((R(&s, 0x098) >> (8 * i)) & 3u);' 'int vzoom = 1;'

# ---- step 24: the large polygons ----
HI=runtime/saturn/vdp1_hi.c
brk hi-no-growth               $HI 'const double hx = (sx - 1) / 2.0,' 'const double hx = 0,'
brk hi-corner-inwards          $HI 'double way = turn < 0 ? -1 : 1,' 'double way = turn < 0 ? 1 : -1,'
brk hi-thin-shapes             $HI 'if (area >= fmax(across, down)) return;' 'return;'
brk hi-no-corner-dots          $HI 'int corner = corners && px != ox' 'int corner = 0 && px != ox'
brk hi-flat-keeps-detail       $HI '        *d = 0;
' ''
brk hi-tint-lost               $HI 'if (!c->bpp8 && (c->mon || c->ccalc == 1 || c->ccalc == 3 || c->ccalc == 7)) {' 'if (0) {'
brk hi-mesh                    $HI 'if ((dx ^ dy) & 1u) return;' ''
brk hi-mesh-fine               $HI 'if ((dx ^ dy) & 1u) return;' 'if ((x ^ y) & 1) return;'
brk hi-user-outside            $HI 'if (c->clip_out && x >= q->ux1' 'if (0 && x >= q->ux1'
brk hi-shadow                  $HI 'if (old & 0x8000u) *p = vdp1_half(old); return;' '*p = vdp1_half(old); return;'
brk hi-end-codes               $HI 'if (!rev && to < (int32_t)c->tw) j1' 'if (0) j1'
brk hi-write-same-value        $HI 'if (b->wrote[i]) b->detail[i >> shift] = 0;' ';'
brk hi-erase                   $HI 'if (at < DOTS) memset(' 'if (0) memset('
brk hi-state-loaded            $HI 'for (int k = 0; k < 2; k++) forget(H.buf[k]);' ''
brk hi-registers-after         $HI '    memcpy(j->vram, st->vdp1_vram, sizeof j->vram);' '    memcpy(j->vram, st->vdp1_vram, sizeof j->vram); j->v = st->vdp1;'
brk hi-band-misses-row         $HI 'h.row0 = (unsigned)k * per;' 'h.row0 = (unsigned)k * per + (k > 0);'
brk hi-interlace               $HI 'h.die = (j->v.fbcr >> 3) & 1;' 'h.die = 0;'
brk hi-level-clip              $HI 'j0 = imax(j0, dir > 0 ? q->x0 - ax : ax - q->x1);' 'j0 = imax(j0, dir > 0 ? q->x0 - ax : 0);'
brk hi-level-codes             $HI 'if (what[u] != VDP1_TX_DOT) continue;
            col = tcol[u] & mask;' 'col = tcol[u] & mask;'
brk hi-level-all               $HI 'const int simple = !c->mesh && !c->clip_out &&' 'const int simple = !c->clip_out &&'
brk hi-no-wait                 $HI 'if (H.running && H.job->b == b) wait_job();' '(void)b;'
brk hi-writes-machine          $HI 'c.fb = b->lo;' 'c.fb = (uint8_t *)H.owner->vdp1_fb[j->v.draw & 1u];'
brk hi-hires-half              $VR '*cols = colmap[x & 1u];' '*cols = colmap[0];'
brk hi-interlace-rows          $VR '*rows = rowmap[pc->dd ? y & 1u : 0];' '*rows = rowmap[0];'
brk hi-picture-size            $VR 'pc->kx = w >= 640 ? ((unsigned)hi_n + 1u) / 2u : (unsigned)hi_n;' 'pc->kx = (unsigned)hi_n;'
brk hi-normal-picture          $VR 'if (!iv) f->px[y * w + x] = out;' 'f->px[y * w + x] = out;'
brk hi-option                  $FEC 'polygons_arg = (int)strtol(argv[++a], NULL, 10);' 'polygons_arg = 1; a++;'
brk hi-not-saved               $FEC '    apply_polygons(f);
    save_settings(f);' '    apply_polygons(f);'
brk hi-menu-hidden             $FEC 'if (ui && (large || f->set.filter != VID_NO_FILTER) &&' 'if (ui && f->set.filter != VID_NO_FILTER &&'
brk hi-movie-normal            $FEC '    if (hp->on) {                                /* with' '    if (0) {                                /* with'
brk hi-movie-late              $FEC 'record_frame_large(hp->px, hp->w, hp->h, f->S->frame.w,' 'if (f->S->st.vdp2.frames & 1u) record_frame(f->S->frame.px, f->S->frame.w, f->S->frame.h, frame_seconds(f->S)); else record_frame_large(hp->px, hp->w, hp->h, f->S->frame.w,'
brk hi-movie-not-averaged      $REC 'if ((w != fw || h != fh) && (' 'if (0 && ('
brk hi-movie-shape             $REC '    it->fw = fw;
    it->fh = fh;' '    it->fw = w;
    it->fh = h;'
brk hi-snap-normal             $FEC 'hp->on ? png_write(p, hp->px, hp->w, hp->h)' '0 ? png_write(p, hp->px, hp->w, hp->h)'

echo "SUMMARY: $caught caught, $missed missed, $broken stale"
[ "$missed" = 0 ] && [ "$broken" = 0 ]
