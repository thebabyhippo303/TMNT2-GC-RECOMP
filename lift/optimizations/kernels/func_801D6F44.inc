/* SPDX-License-Identifier: GPL-3.0-only */

/* normal entry: the same blocks on ctx, the calls through the usual protocol */
void func_801D6F44(CPUState* ctx) {
    /* lr inside this function (the blr would go on in the body) is left to the original as well */
    if (__builtin_expect(!(ctx->pc == 0x801D6F44u && sagas_fp_fast && ctx->lr - 0x801D6F44u >= 0x6Cu), 0)) {
        func_801D6F44_lifted(ctx);
        return;
    }
    const u32 sp = ctx->gpr[1] - 16u, so = (ctx->xer >> 31) & 1u;
    ctx->downcount -= 8;
    mem_write32_nogp(ctx, sp, ctx->gpr[1]);
    ctx->gpr[1] = sp;
    ctx->gpr[0] = ctx->lr;
    mem_write32_nogp(ctx, sp + 20u, ctx->gpr[0]);
    mem_write32_nogp(ctx, sp + 12u, ctx->gpr[31]);
    ctx->gpr[31] = ctx->gpr[3];
    ctx->gpr[0] = mem_read8(ctx, ctx->gpr[3]);
    ctx->cr = (ctx->cr & 0x0FFFFFFFu) | (((ctx->gpr[0] != 0u ? 4u : 2u) | so) << 28);
    if (ctx->gpr[0] == 0u) {
        ctx->downcount -= 1;
        ctx->lr = 0x801D6F8Cu;
        ctx->pc = 0x801E1260u;
        if (!sagas_dct_801E1260(ctx, 0x801D6F8Cu)) return;
        ctx->downcount -= 2;
        const s32 pressed = (s32)ctx->gpr[3];
        ctx->cr = (ctx->cr & 0x0FFFFFFFu) | (((pressed < 0 ? 8u : pressed > 0 ? 4u : 2u) | ((ctx->xer >> 31) & 1u)) << 28);
        if (pressed != 0) {
            ctx->downcount -= 2;
            ctx->gpr[0] = 1u;
            mem_write8_nogp(ctx, ctx->gpr[31], 1u);
        }
    } else {
        ctx->downcount -= 1;
        ctx->lr = 0x801D6F68u;
        ctx->pc = 0x801E1260u;
        if (!sagas_dct_801E1260(ctx, 0x801D6F68u)) return;
        ctx->downcount -= 2;
        const s32 pressed = (s32)ctx->gpr[3];
        ctx->cr = (ctx->cr & 0x0FFFFFFFu) | (((pressed < 0 ? 8u : pressed > 0 ? 4u : 2u) | ((ctx->xer >> 31) & 1u)) << 28);
        if (pressed == 0) {
            ctx->downcount -= 3;
            ctx->gpr[0] = mem_read32(ctx, ctx->gpr[13] - 13136u);
            const s32 mode = (s32)ctx->gpr[0];
            ctx->cr = (ctx->cr & 0x0FFFFFFFu) | (((mode < 1 ? 8u : mode > 1 ? 4u : 2u) | ((ctx->xer >> 31) & 1u)) << 28);
            if (mode != 1) {
                ctx->downcount -= 2;
                ctx->gpr[3] = ctx->gpr[31];
                ctx->lr = 0x801D6F84u;
                ctx->pc = 0x801D6EB4u;
                if (!sagas_dct_801D6EB4(ctx, 0x801D6F84u)) return;
                ctx->downcount -= 1;
            }
        }
    }
    ctx->downcount -= 6;
    const u32 sp1 = ctx->gpr[1];
    const u32 back = mem_read32(ctx, sp1 + 20u);
    ctx->gpr[0] = back;
    ctx->gpr[31] = mem_read32(ctx, sp1 + 12u);
    ctx->gpr[1] = sp1 + 16u;
    ctx->lr = back;
    ctx->pc = back & ~3u;
}
