/* SPDX-License-Identifier: GPL-3.0-only */
#ifdef TMNT2_PS
    ctx->gpr[6] = r_G6; ctx->gpr[7] = r_G7; ctx->gpr[8] = r_G8; ctx->downcount = r_DC;
    if (__builtin_expect(tmnt2_idct(ctx), 1)) {
        r_DC = ctx->downcount; r_CR = ctx->cr; r_CR0 = r_CR >> 28; r_G0 = ctx->gpr[0]; r_G5 = ctx->gpr[5]; r_G9 = ctx->gpr[9]; r_G31 = ctx->gpr[31];
        r_CTR = ctx->ctr; r_G1 = ctx->gpr[1]; r_G3 = ctx->gpr[3]; r_G4 = ctx->gpr[4]; r_G6 = ctx->gpr[6]; r_G7 = ctx->gpr[7]; r_G8 = ctx->gpr[8]; r_XER = ctx->xer; goto label_80222F18;
    }
#endif
