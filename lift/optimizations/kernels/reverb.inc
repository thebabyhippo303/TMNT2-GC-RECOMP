/* SPDX-License-Identifier: GPL-3.0-only */
/* ---- GNIEA4: the sound reverb of one channel (801F2420), whole passes of its loop 801F256C..801F2700 ----
 * A pass is one sample: optional pre-delay, three combs, two all-passes, a low-pass, a third all-pass, the mix. Loads and
 * stores keep the lifted order and every step the lifted rounding (a fused step in double, then to single). Left out is what
 * nobody sees between passes: compare results, registers, FPSCR steps. A pass that meets an odd number (denormal, not finite,
 * 2^40 and more, a tie of the fused step) is taken back and left to the lifted code, as is the loop's last one. */
#ifdef TMNT2_PS
#define T2R_COST 80
T1P u64 t2r_u64(f64 v) { u64 b; memcpy(&b, &v, 8u); return b; }
/* The steps run in single, which is the lifted result (a fused step in double, then to single) unless the double lands on a
 * tie. That is looked at beside the chain, four steps at a time. */
T1P f32 t2r_fma(f32 a, f32 c, f32 b) { return _mm_cvtss_f32(_mm_fmadd_ss(_mm_set_ss(a), _mm_set_ss(c), _mm_set_ss(b))); }
T1P __m256d t2r_ties(__m128 a, __m128 c, __m128 b) {
    const __m256d r = _mm256_fmadd_pd(_mm256_cvtps_pd(a), _mm256_cvtps_pd(c), _mm256_cvtps_pd(b));
    /* the 29 bits a single drops, as a number from 1 up: a tie is the middle one (AVX has no 256-bit integer compare) */
    const __m256d one = _mm256_set1_pd(1.0), low = _mm256_castsi256_pd(_mm256_set1_epi64x(0x1FFFFFFF)), tie = _mm256_castsi256_pd(_mm256_set1_epi64x(0x3FF0000010000000ll));
    return _mm256_cmp_pd(_mm256_or_pd(_mm256_and_pd(r, low), one), tie, _CMP_EQ_OQ);
}
T1P f32 t2r_load(const u8* p) { u32 b; memcpy(&b, p, 4u); return t1_f32(__builtin_bswap32(b)); }
T1P void t2r_store(u8* p, f32 f) { u32 b; memcpy(&b, &f, 4u); b = __builtin_bswap32(b); memcpy(p, &b, 4u); }
/* a register that holds an ordinary single */
T1P int t2r_plain(f64 v) { const f32 f = (f32)v; return t2r_u64((f64)f) == t2r_u64(v) && !t1_odd1(f); }
typedef struct { u8* p; u32 size, w, r; } t2r_line;
T1P int t2r_line_ok(const t2r_line* l, u32 ea) {
    return l->size - 4u < 0x100000u && !((l->size | l->w | l->r | ea) & 3u) && l->w < l->size && l->r < l->size && t1_ram(ea, l->size);
}
T1P u32 t2r_next(u32 at, u32 size, s64* dc) { at += 4u; if (at == size) { *dc -= 1; return 0u; } return at; }
static __attribute__((noinline)) int tmnt2_reverb(CPUState* ctx) {
    u32 n = ctx->ctr;
    if (__builtin_expect(n < 2u || n > 0x1000u || !tmnt2_ps_ready(ctx), 0)) return T1P_LIFTED;
    n--;                                                             /* the last pass is the lifted code's */
    const u32 s = ctx->gpr[27], r1 = ctx->gpr[1], r28 = ctx->gpr[28], io = ctx->gpr[3], so = (ctx->xer >> 31) & 1u;
    if (__builtin_expect(((s | r1 | io) & 3u) || !t1_ram(s, 60u) || !t1_ram(r1 + 88u, 8u) || !t1_ram(io, 4u * n + 4u), 0)) return T1P_LIFTED;
    const u32 ea[6] = {ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], mem_read32(ctx, s + 12u), mem_read32(ctx, s + 32u), mem_read32(ctx, s + 52u)};
    t2r_line L[6] = {{0, ctx->gpr[25], ctx->gpr[21], ctx->gpr[20]}, {0, ctx->gpr[24], ctx->gpr[19], ctx->gpr[18]}, {0, ctx->gpr[23], ctx->gpr[17], ctx->gpr[16]},
                     {0, ctx->gpr[15], ctx->gpr[12], ctx->gpr[11]}, {0, ctx->gpr[14], ctx->gpr[10], ctx->gpr[9]}, {0, mem_read32(ctx, s + 48u), ctx->gpr[8], ctx->gpr[7]}};
    /* nothing the passes write may lie over the words they keep in registers here */
    int ok = t1_apart(io, 4u * n + 4u, s, 60u) && t1_apart(io, 4u * n + 4u, r1 + 88u, 8u) && t1_apart(s, 60u, r1 + 88u, 8u);
    for (int i = 0; i < 6; i++) ok = ok && t2r_line_ok(&L[i], ea[i]) && t1_apart(ea[i], L[i].size, s, 60u) && t1_apart(ea[i], L[i].size, r1 + 88u, 8u);
    if (__builtin_expect(!ok || mem_read32(ctx, r1 + 88u) != 0x43300000u || t2r_u64(ctx->fpr[5]) != 0x4330000080000000ull, 0)) return T1P_LIFTED;
    for (int i = 0; i < 6; i++) L[i].p = t1_ptr(ea[i]);
    /* pre-delay: CR7 "equal" says there is none */
    const int pre = !(ctx->cr & 2u);
    u32 pb = 0u, pc = 0u, pe = 0u, ps = 0u;
    if (pre) {
        if (!t1_ram(r28 + 428u, 16u) || (r28 & 3u)) return T1P_LIFTED;
        pb = mem_read32(ctx, r28 + 428u); pe = ctx->gpr[22] + pb; pc = mem_read32(ctx, r28 + 440u); ps = pb + 440u;
        /* the lifted store of the new place goes to 440 of the delay line, not of the struct: the place it reads never moves */
        if ((pb & 3u) || (pc & 3u) || !t1_ram(pc, 4u) || !t1_ram(ps, 4u)) return T1P_LIFTED;
        const u32 w[2] = {pc, ps};
        for (int i = 0; i < 2; i++) if (!t1_apart(w[i], 4u, s, 60u) || !t1_apart(w[i], 4u, r1 + 88u, 8u) || !t1_apart(w[i], 4u, r28 + 428u, 16u)) return T1P_LIFTED;
        if (!t1_apart(io, 4u * n + 4u, r28 + 428u, 16u) || !t1_apart(r1 + 88u, 8u, r28 + 428u, 16u)) return T1P_LIFTED;
        for (int i = 0; i < 6; i++) if (!t1_apart(ea[i], L[i].size, r28 + 428u, 16u)) return T1P_LIFTED;
    }
    const f64 g2 = ctx->fpr[2], g3 = ctx->fpr[3], g4 = ctx->fpr[4], g6 = ctx->fpr[6], g15 = ctx->fpr[15], g22 = ctx->fpr[22], g23 = ctx->fpr[23], g24 = ctx->fpr[24];
    if (__builtin_expect(!(t2r_plain(g2) && t2r_plain(g3) && t2r_plain(g4) && t2r_plain(g6) && t2r_plain(g15) && t2r_plain(g22) && t2r_plain(g23) && t2r_plain(g24) &&
                           t2r_plain(ctx->fpr[12]) && t2r_plain(ctx->fpr[16]) && t2r_plain(ctx->fpr[17]) && t2r_plain(ctx->fpr[18]) && t2r_plain(ctx->fpr[19]) &&
                           t2r_plain(ctx->fpr[20]) && t2r_plain(ctx->fpr[21]) && t2r_plain(ctx->fpr[25])), 0)) return T1P_LIFTED;
    const f32 f2 = (f32)g2, f3 = (f32)g3, f4 = (f32)g4, f6 = (f32)g6, f15 = (f32)g15, f22 = (f32)g22, f23 = (f32)g23, f24 = (f32)g24;
    f32 x = (f32)ctx->fpr[12], c0 = (f32)ctx->fpr[16], c1 = (f32)ctx->fpr[17], c2 = (f32)ctx->fpr[18], a0 = (f32)ctx->fpr[19], a1 = (f32)ctx->fpr[20], a2 = (f32)ctx->fpr[21], lp = (f32)ctx->fpr[25];
    const __m128 k1 = _mm_set_ps(f2, f24, f23, f22), k2 = _mm_set1_ps(f2), k3 = _mm_set_ps(f3, f2, f2, f15);
    s64 dc = ctx->downcount;
    u8* q = t1_ptr(io);
    u32 done = 0u, sample = 0u, w0 = L[0].w, r0 = L[0].r, w1 = L[1].w, rr1 = L[1].r, w2 = L[2].w, r2 = L[2].r, w3 = L[3].w, r3 = L[3].r, w4 = L[4].w, r4 = L[4].r, w5 = L[5].w, r5 = L[5].r;
    u32 cmpw4 = 0u, cmpr4 = 0u, cmpw5 = 0u, cmpr5 = 0u;
    f32 x0 = x, mix = 0, o8 = 0, o9 = 0;
    int inexact = 0, last_inexact = 0, end = T1P_LIFTED;
    u8 *const pcp = pre ? t1_ptr(pc) : 0, *const psp = pre ? t1_ptr(ps) : 0;
    for (;;) {
        u32 u[6], up = 0u, us = 0u;
        f32 in = x;
        u8 *const p0 = L[0].p + w0, *const p1 = L[1].p + w1, *const p2 = L[2].p + w2, *const p3 = L[3].p + w3, *const p4 = L[4].p + w4, *const p5 = L[5].p + w5;
        s64 cost = T2R_COST;
        if (pre) {
            memcpy(&up, pcp, 4u);
            in = t2r_load(pcp);
            t2r_store(pcp, x);
            const u32 next = pc + 4u, to = next == pe ? pb : next, be = __builtin_bswap32(to);
            memcpy(&us, psp, 4u); memcpy(psp, &be, 4u);
            cost += next == pe ? 10 : 9;
        }
        const f32 b0 = t2r_fma(f22, c0, in), b1 = t2r_fma(f23, c1, in), b2 = t2r_fma(f24, c2, in);
        u32 raw; memcpy(&raw, q + 4, 4u); raw = __builtin_bswap32(raw);
        memcpy(&u[0], p0, 4u); t2r_store(p0, b0);
        memcpy(&u[1], p1, 4u); t2r_store(p1, b1);
        const f32 n0 = t2r_load(L[0].p + r0), n1 = t2r_load(L[1].p + rr1);
        memcpy(&u[2], p2, 4u); t2r_store(p2, b2);
        const f32 n2 = t2r_load(L[2].p + r2);
        const f32 t0 = (n0 + n1) + n2;
        const f32 d0 = t2r_fma(f2, a0, t0);
        memcpy(&u[3], p3, 4u); t2r_store(p3, d0);
        const f32 t1 = -t2r_fma(f2, d0, -a0);
        const f32 e0 = t2r_load(L[3].p + r3);
        const f32 d1 = t2r_fma(f2, a1, t1);
        memcpy(&u[4], p4, 4u); t2r_store(p4, d1);
        const f32 t2 = -t2r_fma(f2, d1, -a1);
        const f32 e1 = t2r_load(L[4].p + r4);
        const f32 t3 = t2 * f6;
        const f32 l = t2r_fma(f15, lp, t3);
        const f32 d2 = t2r_fma(f2, a2, l);
        memcpy(&u[5], p5, 4u); t2r_store(p5, d2);
        const f32 t4 = -t2r_fma(f2, d2, -a2);
        const f32 m = f4 * x;
        const f32 e2 = t2r_load(L[5].p + r5);
        const f32 t = t2r_fma(f3, t4, m);
        const __m128 tv = _mm_set_ss(t), tr = _mm_round_ss(tv, tv, _MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC);
        /* everything that would need the lifted code: a tie, an odd number, a product at the edge of the denormals */
        const __m256d tie = _mm256_or_pd(_mm256_or_pd(t2r_ties(k1, _mm_set_ps(a0, c2, c1, c0), _mm_set_ps(t0, in, in, in)),
                                                            t2r_ties(k2, _mm_set_ps(d1, a1, d0, d0), _mm_set_ps(-a1, t1, -a0, -a0))),
                                            t2r_ties(k3, _mm_set_ps(t4, d2, a2, lp), _mm_set_ps(m, -a2, l, t3)));
        const __m128i odd = _mm_or_si128(t1_odd(_mm_set_ps(in, n2, n1, n0)), t1_odd(_mm_set_ps(l, e2, e1, e0)));
        const f32 h0 = n0 + n1;
        const __m128i tiny = _mm_or_si128(_mm_or_si128(t1_tiny(_mm_set_ps(h0, b2, b1, b0)), t1_tiny(_mm_set_ps(t1, d0, t0, t2))), _mm_or_si128(t1_tiny(_mm_set_ps(t3, d1, d2, t4)), t1_tiny(_mm_set_ps(m, t, m, t))));
        const __m128 small = _mm_and_ps(_mm_set_ps(m, m, t3, t3), _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF)));
        const int bad = (_mm256_movemask_pd(tie) != 0) | !_mm_testz_si128(odd, odd) | !_mm_testz_si128(tiny, tiny) | _mm_movemask_ps(_mm_cmpeq_ps(small, _mm_set1_ps(0x1p-126f))) |
                        !(_mm_cvtss_f32(tr) > -2147483648.0f && _mm_cvtss_f32(tr) < 2147483648.0f);
        if (__builtin_expect(bad, 0)) {                        /* take the pass back, newest store first */
            memcpy(p5, &u[5], 4u); memcpy(p4, &u[4], 4u); memcpy(p3, &u[3], 4u); memcpy(p2, &u[2], 4u); memcpy(p1, &u[1], 4u); memcpy(p0, &u[0], 4u);
            if (pre) { memcpy(psp, &us, 4u); memcpy(pcp, &up, 4u); }
            break;
        }
        const u32 word = __builtin_bswap32((u32)_mm_cvttss_si32(tv));
        memcpy(q, &word, 4u);
        q += 4;
        inexact |= last_inexact; last_inexact = _mm_cvtss_f32(tr) != t;
        x0 = in; o8 = m; o9 = d2; mix = t; sample = raw;
        x = (f32)(s32)raw;
        c0 = n0; c1 = n1; c2 = n2; a0 = e0; a1 = e1; a2 = e2; lp = l;
        w0 = t2r_next(w0, L[0].size, &dc); r0 = t2r_next(r0, L[0].size, &dc); w1 = t2r_next(w1, L[1].size, &dc); rr1 = t2r_next(rr1, L[1].size, &dc);
        w2 = t2r_next(w2, L[2].size, &dc); r2 = t2r_next(r2, L[2].size, &dc); w3 = t2r_next(w3, L[3].size, &dc); r3 = t2r_next(r3, L[3].size, &dc);
        cmpw4 = w4 + 4u; cmpr4 = r4 + 4u; cmpw5 = w5 + 4u; cmpr5 = r5 + 4u;
        w4 = t2r_next(w4, L[4].size, &dc); r4 = t2r_next(r4, L[4].size, &dc); w5 = t2r_next(w5, L[5].size, &dc); r5 = t2r_next(r5, L[5].size, &dc);
        dc -= cost;
        if (++done == n) break;
        if (dc <= -(s64)CG_LOOP_BUDGET) { end = T1P_LEFT; break; }
    }
    if (done == 0u) return T1P_LIFTED;
    if (end != T1P_LEFT && dc <= -(s64)CG_LOOP_BUDGET) end = T1P_LEFT;   /* passes are left: the back edge leaves */
    mem_write32_nogp(ctx, r1 + 92u, sample ^ 0x80000000u);
    if (pre) {
        ctx->gpr[30] = pb;
        ctx->fpr[13] = ctx->ps1[13] = x0;
    } else ctx->fpr[13] = x0;
    ctx->gpr[3] = io + 4u * done; ctx->gpr[26] = ea[5]; ctx->gpr[29] = sample ^ 0x80000000u; ctx->gpr[31] = 0xFFFFFFFCu;
    ctx->gpr[21] = w0; ctx->gpr[20] = r0; ctx->gpr[19] = w1; ctx->gpr[18] = rr1; ctx->gpr[17] = w2; ctx->gpr[16] = r2;
    ctx->gpr[12] = w3; ctx->gpr[11] = r3; ctx->gpr[10] = w4; ctx->gpr[9] = r4; ctx->gpr[8] = w5; ctx->gpr[7] = r5;
#define T2R_CMP(a, b) (((s32)(a) < (s32)(b) ? 8u : (s32)(a) > (s32)(b) ? 4u : 2u) | so)
    ctx->cr = (ctx->cr & 0x00FFF00Fu) | T2R_CMP(cmpw4, L[4].size) << 28 | T2R_CMP(cmpr4, L[4].size) << 24 | T2R_CMP(cmpw5, L[5].size) << 8 | T2R_CMP(cmpr5, L[5].size) << 4;
    ctx->fpr[8] = ctx->ps1[8] = o8; ctx->fpr[9] = ctx->ps1[9] = o9;
    { const u64 i2d = 0x4330000000000000ull | (sample ^ 0x80000000u); memcpy(&ctx->fpr[10], &i2d, 8u); }
    ctx->fpr[12] = ctx->ps1[12] = x;
    ctx->fpr[16] = c0; ctx->fpr[17] = ctx->ps1[17] = c1; ctx->fpr[18] = ctx->ps1[18] = c2;
    ctx->fpr[19] = ctx->ps1[19] = a0; ctx->fpr[20] = ctx->ps1[20] = a1; ctx->fpr[21] = ctx->ps1[21] = a2; ctx->fpr[25] = lp;
    /* FPSCR of all the conversions: the sticky bit if an earlier one was not exact, then the last one's */
    u64 res = 0u;
    if (inexact) (void)ppc_fctiw(ctx, 0.5, true, &res);
    (void)ppc_fctiw(ctx, mix, true, &res);
    memcpy(&ctx->fpr[14], &res, 8u); ctx->ps1[14] = mix;
    ctx->ctr -= done;
    ctx->downcount = dc;
    if (end == T1P_LEFT) ctx->pc = 0x801F256Cu;
    return end;
}
#endif
