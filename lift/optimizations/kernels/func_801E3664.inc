/* SPDX-License-Identifier: GPL-3.0-only */
/* __OSGetSystemTime with its three callees inline. Everything that could make a call leave early is tested before the
   first store (verdicts, hook, depth, budget with a margin over the 35 cycles up to the last call's check, a stack
   frame wholly in RAM); only the interrupt exit of 801DFA1C remains, and there the state is already the lifted one. */
static inline __attribute__((always_inline)) int tmnt2_801E3664_ready(sagas_dc_site_t* s, u32 target) {
    u32 h = s->h;
    if (__builtin_expect(s->ver != sagas_dc_ver, 0)) h = sagas_dc_site_resolve(target, s);
    return h == (SDC_GEN << 16);
}
void func_801E3664(CPUState* ctx) {
    static sagas_dc_site_t s_E0C, s_A5C, s_E34;
    const u32 sp = ctx->gpr[1];
    if (__builtin_expect(!(ctx->pc == 0x801E3664u && sagas_fp_fast && !ctx->exception && !sagas_dc_hook &&
                           sagas_dc_depth < SAGAS_DC_MAX_DEPTH && ctx->downcount > 64 - (s64)SAGAS_DC_BUDGET &&
                           nimbus_ppc_ram_offset(sp - 32u) <= NIMBUS_FIXED_RAM_SIZE - 40u &&
                           tmnt2_801E3664_ready(&s_E0C, 0x801DF9F4u) && tmnt2_801E3664_ready(&s_A5C, 0x801E3644u) &&
                           tmnt2_801E3664_ready(&s_E34, 0x801DFA1Cu)), 0)) {
        func_801E3664_lifted(ctx);
        return;
    }
    /* 801E3664..90: prologue */
    ctx->downcount -= 7;
    const u32 lr = ctx->lr;
    ctx->gpr[0] = lr;
    mem_write32_nogp(ctx, sp + 4u, lr);
    mem_write32_nogp(ctx, sp - 32u, sp);
    mem_write32_nogp(ctx, sp - 4u, ctx->gpr[31]);
    mem_write32_nogp(ctx, sp - 8u, ctx->gpr[30]);
    mem_write32_nogp(ctx, sp - 12u, ctx->gpr[29]);
    ctx->gpr[1] = sp - 32u;
    ctx->lr = 0x801E3680u;
    tmnt2_801DF9F4(ctx);
    ctx->downcount -= 2;
    ctx->gpr[31] = ctx->gpr[3];
    ctx->lr = 0x801E3688u;
    tmnt2_801E3644(ctx);
    /* 801E3688..B4: add the boot time (800030D8) to the time base */
    ctx->downcount -= 7;
    ctx->gpr[6] = 0x80000000u;
    const u32 boot_lo = mem_read32(ctx, 0x800030DCu);
    ctx->gpr[5] = boot_lo;
    const u32 boot_hi = mem_read32(ctx, 0x800030D8u);
    ctx->gpr[0] = boot_hi;
    const u64 lo = (u64)boot_lo + (u64)ctx->gpr[4];
    const u64 hi = (u64)boot_hi + (u64)ctx->gpr[3] + (lo >> 32);
    ctx->gpr[29] = (u32)lo;
    ctx->gpr[30] = (u32)hi;
    ctx->xer = (ctx->xer & ~0x20000000u) | (((u32)(hi >> 32) & 1u) << 29);
    ctx->gpr[3] = ctx->gpr[31];
    ctx->lr = 0x801E36A4u;
    if (__builtin_expect(!tmnt2_801DFA1C(ctx), 0)) return;      /* pc = 801DFA38, as the lifted code leaves */
    /* 801E36A4..DC: epilogue */
    ctx->downcount -= 10;
    ctx->gpr[4] = ctx->gpr[29];
    ctx->gpr[3] = ctx->gpr[30];
    const u32 sp1 = ctx->gpr[1];
    const u32 back = mem_read32(ctx, sp1 + 36u);
    ctx->gpr[0] = back;
    ctx->gpr[31] = mem_read32(ctx, sp1 + 28u);
    ctx->gpr[30] = mem_read32(ctx, sp1 + 24u);
    ctx->gpr[29] = mem_read32(ctx, sp1 + 20u);
    ctx->gpr[1] = sp1 + 32u;
    ctx->lr = back;
    ctx->pc = back & ~3u;
    /* a blr back into this function goes on inside the lifted body, under its loop budget */
    if (__builtin_expect((ctx->pc == 0x801E3680u || ctx->pc == 0x801E3688u || ctx->pc == 0x801E36A4u) &&
                         ctx->downcount > -(s64)CG_LOOP_BUDGET, 0))
        func_801E3664_lifted(ctx);
}
