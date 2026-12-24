/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 heatmzr */
/*
 * sse_ftz_test.c -- XMM_BINOP_FTZ gives the same bits with SSE2 and in plain C (ARM).
 * Build it both ways; the two print the same checksum. NaNs count as one value.
 *
 *   for d in "" -DRECOMP_FTZ_PLAIN_C; do gcc -O2 -I port/src/recomp $d port/tests/sse_ftz_test.c \
 *       port/src/recomp/recomp_sse_ftz.c port/src/recomp/recomp_sse_approx.c -lm -o sse_ftz_test && ./sse_ftz_test; done
 */
#include "recomp_types.h"
ptrdiff_t g_xbox_mem_offset;
static uint32_t s = 2463534242u;
static uint32_t rnd(void) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
/* any bits, small numbers, and numbers around the smallest normal float */
static uint32_t val(int kind)
{
    uint32_t r = rnd();
    if (kind == 0) return r;
    if (kind == 1) return (r & 0x807FFFFFu) | (rnd() % 4u) << 23;
    return (r & 0x807FFFFFu) | (60u + rnd() % 8u) << 23;      /* products near 2^-126 */
}
static uint64_t h = 1469598103934665603ull;
static unsigned long zeros, tiny;
static void add(recomp_xmm_t v)
{
    int i;
    for (i = 0; i < 4; i++) {
        uint32_t u = v.u[i], m = u & 0x7FFFFFFFu;
        if (m > 0x7F800000u) u = 0x7FC00000u;
        zeros += m == 0; tiny += m && m < 0x00800000u;
        h = (h ^ u) * 1099511628211ull;
    }
}
int main(void)
{
    int mode, n, i, k;
    for (mode = 0; mode < 2; mode++) {
        recomp_ldmxcsr(mode ? 0x9F80u : 0x1F80u);
        tiny = 0;
        for (n = 0; n < 3000000; n++) {
            recomp_xmm_t a, b, d;
            k = n % 3;
            for (i = 0; i < 4; i++) { a.u[i] = val(k); b.u[i] = val(k); }
            d = a; XMM_BINOP_FTZ(d, b, +=); add(d);
            d = a; XMM_BINOP_FTZ(d, b, -=); add(d);
            d = a; XMM_BINOP_FTZ(d, b, *=); add(d);
            d = a; XMM_BINOP_FTZ(d, b, /=); add(d);
        }
        if (mode && tiny) { printf("FAIL: %lu denormal results with flush-to-zero on\n", tiny); return 1; }
        if (!mode && !tiny) { printf("FAIL: no denormal result was tried\n"); return 1; }
    }
    printf("sse_ftz_test: checksum %016llx, %lu zeros\n", (unsigned long long)h, zeros);
    return 0;
}
