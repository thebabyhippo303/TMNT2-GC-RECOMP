/* tmnt2_ps.h - GNIEA4: the vector loops of the shadow, skinning and movie code, and the register save helpers.
 *
 * The lifted code computes a paired single as two doubles, rounds each to single, and writes registers and FPSCR after
 * every instruction. Here every value is a single from the start: four lanes at a time give the same bits, because
 *   - add, sub and mul of singles in double, then rounded to single, is the single operation;
 *   - ps_madd rounds the exact a * c + b once to single, which is the host's fused single operation;
 *   - a denormal result of a fused step may round twice: it goes to the lifted code. Paired stores write denormals as zero.
 * tmnt2_ps_ready() checks the modes. Inputs that are denormal, not finite or huge go to the lifted code, from the top of
 * the pass they appear in, so no NaN or overflow rule is needed here. Every way out leaves the lifted code's registers,
 * cycle count and pc. */
#include "sagas_dc.h"
#include "nimbus_fp_inline.h"
#include "cg_ps.h"
#ifndef TMNT2_PS_H
#define TMNT2_PS_H

/* ---- _savegpr_N / _restgpr_N / _savefpr_N / _restfpr_N ----
 * The lift has one function for each register, each running into the next: no call of one ever returned to its caller's
 * thunk, so every call went back to the host and came forward again one register at a time. Here one call does it all. */
static inline __attribute__((always_inline)) void tmnt2_gprs(CPUState* ctx, u32 first, int restore) {
    const u32 base = ctx->gpr[11] - 4u * (32u - first);
    for (u32 r = first; r < 32u; r++) {
        if (restore) ctx->gpr[r] = mem_read32(ctx, base + 4u * (r - first));
        else mem_write32_nogp(ctx, base + 4u * (r - first), ctx->gpr[r]);
    }
    ctx->downcount -= (s64)(32u - first) + 1;
    ctx->pc = ctx->lr & ~3u;
}
#define TMNT2_GPR_HELPER(addr, first, restore, lifted)                                                                  \
    void func_##addr(CPUState* ctx) {                                                                                   \
        if (__builtin_expect(ctx->pc == 0x##addr##u, 1)) tmnt2_gprs(ctx, (first), (restore));                           \
        else lifted(ctx);                                                                                               \
    }

#if defined(NIMBUS_FP_PAIRS) && defined(NIMBUS_NO_FASTMEM)
#define TMNT2_PS 1

#define T1P static inline __attribute__((always_inline))
enum { T1P_NONE = -1, T1P_LIFTED = 0, T1P_LEFT = 1, T1P_DONE = 2 };   /* nothing done / go on in the lifted code / return / loop finished */

T1P int tmnt2_ps_ready(const CPUState* ctx) {
    /* FP on, round to nearest. The host either flushes denormals both ways or not at all: not at all is the game (the lifted
       code sets FPSCR[NI] and leaves the host's own mode alone). A kernel must give the lifted result in both. */
    const u32 csr = _mm_getcsr();
    return (ctx->msr & 0x2000u) && (ctx->fpscr & 3u) == 0u && (csr & 0x6000u) == 0u && ((csr & 0x8040u) == 0u || (csr & 0x8040u) == 0x8040u);
}
T1P int tmnt2_ps_float(CPUState* ctx) { return cgps_float_load(ctx, 0, false) && cgps_float_store(ctx, 0, false); }
T1P int t1_ram(u32 ea, u32 n) { return nimbus_ppc_ram_offset(ea) <= NIMBUS_FIXED_RAM_SIZE - n; }
T1P u8* t1_ptr(u32 ea) { return NIMBUS_FIXED_RAM + nimbus_ppc_ram_offset(ea); }
/* two RAM ranges share no byte */
T1P int t1_apart(u32 a, u32 n, u32 b, u32 m) {
    const u32 x = nimbus_ppc_ram_offset(a), y = nimbus_ppc_ram_offset(b);
    return x + n <= y || y + m <= x;
}
T1P __m128i t1_swap(__m128i v) {
    return _mm_shuffle_epi8(v, _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3));
}
T1P __m128i t1_bits(const u8* p) { return t1_swap(_mm_loadu_si128((const __m128i*)p)); }
/* three floats and 1.0: the pair (x, y) and the single load (z, 1.0) next to each other */
T1P __m128 t1_xyz1(__m128i bits) { return _mm_blend_ps(_mm_castsi128_ps(bits), _mm_set1_ps(1.0f), 8); }
/* lanes that need the lifted code: denormal, not finite, or 2^40 and more */
T1P __m128i t1_odd(__m128 v) {
    const __m128i mag = _mm_and_si128(_mm_castps_si128(v), _mm_set1_epi32(0x7FFFFFFF));
    return _mm_or_si128(_mm_cmpgt_epi32(mag, _mm_set1_epi32(0x537FFFFF)),
                        _mm_and_si128(_mm_cmpgt_epi32(_mm_set1_epi32(0x00800000), mag), _mm_cmpgt_epi32(mag, _mm_setzero_si128())));
}
/* denormal lanes only */
T1P __m128i t1_tiny(__m128 v) {
    const __m128i mag = _mm_and_si128(_mm_castps_si128(v), _mm_set1_epi32(0x7FFFFFFF));
    return _mm_and_si128(_mm_cmpgt_epi32(_mm_set1_epi32(0x00800000), mag), _mm_cmpgt_epi32(mag, _mm_setzero_si128()));
}
T1P int t1_any(__m128i v) { return !_mm_testz_si128(v, v); }
T1P int t1_odd1(f32 v) { return t1_any(t1_odd(_mm_set_ss(v))); }
T1P void t1_store3(u8* p, __m128 v) {
    const __m128i b = t1_swap(_mm_castps_si128(v));
    const u32 z = (u32)_mm_extract_epi32(b, 2);
    _mm_storel_epi64((__m128i*)p, b);
    memcpy(p + 8, &z, 4u);
}
/* registers fa, fb = the low and the high pair of v */
T1P void t1_set2(CPUState* ctx, unsigned a, unsigned b, __m128 v) {
    const __m128d lo = _mm_cvtps_pd(v), hi = _mm_cvtps_pd(_mm_movehl_ps(v, v));
    _mm_storel_pd(&ctx->fpr[a], lo); _mm_storeh_pd(&ctx->ps1[a], lo);
    _mm_storel_pd(&ctx->fpr[b], hi); _mm_storeh_pd(&ctx->ps1[b], hi);
}
T1P void t1_set1(CPUState* ctx, unsigned a, f32 v0, f32 v1) { ctx->fpr[a] = v0; ctx->ps1[a] = v1; }
T1P f32 t1_lane(__m128 v, int i) { return i == 0 ? _mm_cvtss_f32(v) : i == 1 ? _mm_cvtss_f32(_mm_movehdup_ps(v)) : _mm_cvtss_f32(_mm_movehl_ps(v, v)); }
T1P void t1_fprf(CPUState* ctx, f32 v) { ctx->fpscr = nimbus_fp_set_fprf(ctx->fpscr, nimbus_ppc_classify_f32_(v)); }
T1P f32 t1_f32(u32 bits) { f32 f; memcpy(&f, &bits, 4u); return f; }
#define T1_DUP(v, i) _mm_shuffle_ps((v), (v), _MM_SHUFFLE(i, i, i, i))

/* ---- 802761C8: points through a matrix ---- */
/* registers f8, f9 = a vector as the loads leave it, whatever its bits are */
T1P void t1_vector_regs(CPUState* ctx, __m128i raw) {
    ctx->fpr[8] = nimbus_psq_f32((u32)_mm_cvtsi128_si32(raw)); ctx->ps1[8] = nimbus_psq_f32((u32)_mm_extract_epi32(raw, 1));
    ctx->fpr[9] = nimbus_psq_f32((u32)_mm_extract_epi32(raw, 2)); ctx->ps1[9] = 1.0;
}
static __attribute__((noinline, unused)) int tmnt2_points(CPUState* ctx) {
    const int head = ctx->pc == 0x802761F8u;
    if (__builtin_expect(!(tmnt2_ps_ready(ctx) && tmnt2_ps_float(ctx)), 0)) return T1P_LIFTED;
    s64 dc = ctx->downcount;
    u32 n, src, dst;
    __m128 r0, r1, r2, r3;
    __m128i raw;
    if (!head) {
        const u32 m = ctx->gpr[6];
        n = ctx->gpr[5]; src = ctx->gpr[4]; dst = ctx->gpr[3];
        if (__builtin_expect(n - 1u >= 0x10000u || ((m | src | dst) & 3u) || !t1_ram(m, 64u), 0)) return T1P_LIFTED;
        const u8* const p = t1_ptr(m);
        r0 = t1_xyz1(t1_bits(p)); r1 = t1_xyz1(t1_bits(p + 16)); r2 = t1_xyz1(t1_bits(p + 32)); r3 = t1_xyz1(t1_bits(p + 48));
        dc -= 13;
    } else {   /* back after a slice: the matrix and the vector are in the registers */
        n = ctx->ctr; src = ctx->gpr[4] - 8u; dst = ctx->gpr[5] + 4u;
        if (__builtin_expect(n - 1u >= 0x10000u || ((src | dst) & 3u), 0)) return T1P_LIFTED;
#define T1_BACK(a, b) _mm_set_ps((f32)ctx->ps1[b], (f32)ctx->fpr[b], (f32)ctx->ps1[a], (f32)ctx->fpr[a])
#define T1_SAME(v, a, b) (t1_lane(v, 0) == ctx->fpr[a] && t1_lane(v, 1) == ctx->ps1[a] && t1_lane(v, 2) == ctx->fpr[b] && ctx->ps1[b] == 1.0)
        r0 = T1_BACK(0, 1); r1 = T1_BACK(2, 3); r2 = T1_BACK(4, 5); r3 = T1_BACK(6, 7);
        const __m128 v = T1_BACK(8, 9);
        if (!(T1_SAME(r0, 0, 1) && T1_SAME(r1, 2, 3) && T1_SAME(r2, 4, 5) && T1_SAME(r3, 6, 7) && T1_SAME(v, 8, 9))) return T1P_LIFTED;
        raw = _mm_castps_si128(v);
    }
    if (__builtin_expect(!t1_ram(src, 12u * n + 16u) || !t1_ram(dst, 12u * n), 0)) return T1P_LIFTED;
    if (__builtin_expect(t1_any(_mm_or_si128(_mm_or_si128(t1_odd(r0), t1_odd(r1)), _mm_or_si128(t1_odd(r2), t1_odd(r3)))), 0)) return T1P_LIFTED;
    const u8* s = t1_ptr(src);
    u8* d = t1_ptr(dst);
    if (!head) raw = t1_bits(s);
    __m128 out = _mm_setzero_ps();
    u32 i = 0;
    int end;
    for (;;) {
        const __m128 v = t1_xyz1(raw);
        if (__builtin_expect(t1_any(t1_odd(v)), 0)) {
            if (i == 0) return T1P_LIFTED;                                                       /* nothing done yet */
            end = T1P_LIFTED; break;
        }
        const __m128 s0 = _mm_fmadd_ps(r0, T1_DUP(v, 0), r3), s1 = _mm_fmadd_ps(r1, T1_DUP(v, 1), s0), s2 = _mm_fmadd_ps(r2, T1_DUP(v, 2), s1);
        if (__builtin_expect(t1_any(_mm_or_si128(_mm_or_si128(t1_tiny(s0), t1_tiny(s1)), t1_tiny(s2))), 0)) {
            if (i == 0) return T1P_LIFTED;
            end = T1P_LIFTED; break;
        }
        out = s2;
        s += 12;
        raw = t1_bits(s);                                                  /* the next vector is read before this one is written */
        t1_store3(d, out);
        d += 12;
        dc -= 11;
        if (++i == n) { end = T1P_DONE; break; }
        if (dc <= -(s64)CG_LOOP_BUDGET) { end = T1P_LEFT; break; }
    }
    if (!head) { t1_set2(ctx, 0, 1, r0); t1_set2(ctx, 2, 3, r1); t1_set2(ctx, 4, 5, r2); t1_set2(ctx, 6, 7, r3); }
    t1_vector_regs(ctx, raw);
    t1_set2(ctx, 10, 11, out);
    t1_fprf(ctx, t1_lane(out, 2));
    ctx->gpr[4] = src + 8u + 12u * i;
    ctx->gpr[5] = dst - 4u + 12u * i;
    ctx->ctr = n - i;
    if (end == T1P_DONE) { dc -= 1; ctx->pc = ctx->lr & ~3u; end = T1P_LEFT; } else ctx->pc = 0x802761F8u;
    ctx->downcount = dc;
    return end;
}
/* one point, for a caller that keeps the registers itself; 0: nothing done, the call has to be made */
typedef struct { __m128 r[4]; } t1_matrix;
T1P int t1_matrix_load(u32 m, t1_matrix* x) {
    if (!t1_ram(m, 64u) || (m & 3u)) return 0;
    const u8* const p = t1_ptr(m);
    for (int i = 0; i < 4; i++) x->r[i] = t1_xyz1(t1_bits(p + 16 * i));
    return !t1_any(_mm_or_si128(_mm_or_si128(t1_odd(x->r[0]), t1_odd(x->r[1])), _mm_or_si128(t1_odd(x->r[2]), t1_odd(x->r[3]))));
}
T1P int t1_point(const t1_matrix* m, u32 src, u32 dst, __m128i* next, __m128* out) {
    if (((src | dst) & 3u) || !t1_ram(src, 28u) || !t1_ram(dst, 12u)) return 0;
    const u8* const s = t1_ptr(src);
    const __m128 v = t1_xyz1(t1_bits(s));
    if (t1_any(t1_odd(v))) return 0;
    const __m128 s0 = _mm_fmadd_ps(m->r[0], T1_DUP(v, 0), m->r[3]), s1 = _mm_fmadd_ps(m->r[1], T1_DUP(v, 1), s0);
    *out = _mm_fmadd_ps(m->r[2], T1_DUP(v, 2), s1);
    if (t1_any(_mm_or_si128(_mm_or_si128(t1_tiny(s0), t1_tiny(s1)), t1_tiny(*out)))) return 0;
    *next = t1_bits(s + 12);
    t1_store3(t1_ptr(dst), *out);
    return 1;
}

#elif defined(__x86_64__) && defined(__FMA__) && defined(NIMBUS_NO_FASTMEM)
#error "tmnt2_ps.h: the kernels would be left out of this build"
#endif /* pairs */
#endif
