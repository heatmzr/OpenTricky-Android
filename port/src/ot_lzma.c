/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_lzma.c -- raw LZMA1 decoder (see ot_lzma.h), written from the LZMA
 * specification: a binary range decoder with adaptive 11-bit probabilities,
 * literals coded with the previous byte (and, after a match, the byte at the
 * last distance), lengths with a choice/low/mid/high coder, distances with a
 * 6-bit slot, reverse bit trees and 4 aligned bits, and four repeat
 * distances. One stream per call, empty dictionary, output into one buffer
 * (the buffer is the dictionary).
 */
#include "ot_lzma.h"

#include <string.h>

#define NUM_STATES 12
#define POS_BITS_MAX 4
#define END_POS_MODEL 14
#define FULL_DISTANCES 128
#define ALIGN_BITS 4
#define MATCH_MIN 2

/* the probabilities, one uint16 each, in this order */
enum {
    P_IS_MATCH = 0,                                         /* 12 x 16 */
    P_IS_REP = P_IS_MATCH + (NUM_STATES << POS_BITS_MAX),   /* 12 */
    P_IS_REP_G0 = P_IS_REP + NUM_STATES,
    P_IS_REP_G1 = P_IS_REP_G0 + NUM_STATES,
    P_IS_REP_G2 = P_IS_REP_G1 + NUM_STATES,
    P_IS_REP0_LONG = P_IS_REP_G2 + NUM_STATES,              /* 12 x 16 */
    P_POS_SLOT = P_IS_REP0_LONG + (NUM_STATES << POS_BITS_MAX),  /* 4 x 64 */
    P_POS = P_POS_SLOT + 4 * 64,                            /* 1 + 128 - 14 */
    P_ALIGN = P_POS + 1 + FULL_DISTANCES - END_POS_MODEL,   /* 16 */
    P_LEN = P_ALIGN + (1 << ALIGN_BITS),                    /* 514 */
    P_REP_LEN = P_LEN + 514,                                /* 514 */
    P_LIT = P_REP_LEN + 514                                 /* 0x300 << (lc + lp) */
};
/* length coder layout, from its base */
#define L_CHOICE 0
#define L_CHOICE2 1
#define L_LOW 2                     /* 16 x 8 */
#define L_MID (L_LOW + 16 * 8)      /* 16 x 8 */
#define L_HIGH (L_MID + 16 * 8)     /* 256 */

typedef struct {
    const unsigned char *in, *end;
    uint32_t range, code;
    int bad;                        /* read past the input */
} Rc;

static unsigned char rc_byte(Rc *rc)
{
    if (rc->in < rc->end) return *rc->in++;
    rc->bad = 1;
    return 0;
}

static void rc_norm(Rc *rc)
{
    if (rc->range < (1u << 24)) {
        rc->range <<= 8;
        rc->code = (rc->code << 8) | rc_byte(rc);
    }
}

static int rc_bit(Rc *rc, uint16_t *p)
{
    uint32_t bound = (rc->range >> 11) * *p;
    int bit;
    if (rc->code < bound) {
        rc->range = bound;
        *p = (uint16_t)(*p + ((2048u - *p) >> 5));
        bit = 0;
    } else {
        rc->range -= bound;
        rc->code -= bound;
        *p = (uint16_t)(*p - (*p >> 5));
        bit = 1;
    }
    rc_norm(rc);
    return bit;
}

static uint32_t rc_direct(Rc *rc, int n)
{
    uint32_t r = 0;
    while (n--) {
        rc->range >>= 1;
        if (rc->code >= rc->range) { rc->code -= rc->range; r = (r << 1) | 1; }
        else r <<= 1;
        rc_norm(rc);
    }
    return r;
}

static uint32_t tree(Rc *rc, uint16_t *p, int bits)
{
    uint32_t m = 1;
    int i;
    for (i = 0; i < bits; i++) m = (m << 1) | (uint32_t)rc_bit(rc, &p[m]);
    return m - (1u << bits);
}

static uint32_t tree_rev(Rc *rc, uint16_t *p, int bits)
{
    uint32_t m = 1, sym = 0;
    int i;
    for (i = 0; i < bits; i++) {
        uint32_t b = (uint32_t)rc_bit(rc, &p[m]);
        m = (m << 1) | b;
        sym |= b << i;
    }
    return sym;
}

static uint32_t len_dec(Rc *rc, uint16_t *p, uint32_t pos_state)
{
    if (!rc_bit(rc, &p[L_CHOICE])) return tree(rc, p + L_LOW + (pos_state << 3), 3);
    if (!rc_bit(rc, &p[L_CHOICE2])) return 8 + tree(rc, p + L_MID + (pos_state << 3), 3);
    return 16 + tree(rc, p + L_HIGH, 8);
}

int ot_lzma_decode(unsigned char *out, size_t out_len, const unsigned char *src, size_t src_len,
                   int lc, int lp, int pb, void *work)
{
    uint16_t *P = (uint16_t *)work;
    size_t n_probs, i, pos = 0;
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0, state = 0;
    uint32_t pb_mask, lp_mask;
    Rc rc;

    if (lc < 0 || lc > 8 || lp < 0 || lp > 4 || pb < 0 || pb > 4 || !out || !src || !work) return -1;
    n_probs = (size_t)P_LIT + ((size_t)0x300 << (lc + lp));
    for (i = 0; i < n_probs; i++) P[i] = 1024;
    pb_mask = (1u << pb) - 1;
    lp_mask = (1u << lp) - 1;

    if (src_len < 5 || src[0] != 0) return -1;
    rc.in = src + 5;
    rc.end = src + src_len;
    rc.range = 0xFFFFFFFFu;
    rc.code = (uint32_t)src[1] << 24 | (uint32_t)src[2] << 16 | (uint32_t)src[3] << 8 | src[4];
    rc.bad = 0;
    if (rc.code == rc.range) return -1;

    while (pos < out_len) {
        uint32_t pos_state = (uint32_t)pos & pb_mask, len;
        if (!rc_bit(&rc, &P[P_IS_MATCH + (state << POS_BITS_MAX) + pos_state])) {
            /* literal */
            uint32_t prev = pos ? out[pos - 1] : 0, sym = 1;
            uint16_t *lit = P + P_LIT +
                0x300u * (((((uint32_t)pos & lp_mask)) << lc) + (prev >> (8 - lc)));
            if (state >= 7) {
                uint32_t mb;
                if (rep0 >= pos) return -1;
                mb = out[pos - rep0 - 1];
                do {
                    uint32_t mbit = (mb >> 7) & 1, bit;
                    mb <<= 1;
                    bit = (uint32_t)rc_bit(&rc, &lit[((1 + mbit) << 8) + sym]);
                    sym = (sym << 1) | bit;
                    if (mbit != bit) break;
                } while (sym < 0x100);
            }
            while (sym < 0x100) sym = (sym << 1) | (uint32_t)rc_bit(&rc, &lit[sym]);
            out[pos++] = (unsigned char)sym;
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            if (rc.bad) return -1;
            continue;
        }
        if (rc_bit(&rc, &P[P_IS_REP + state])) {
            if (!pos) return -1;
            if (!rc_bit(&rc, &P[P_IS_REP_G0 + state])) {
                if (!rc_bit(&rc, &P[P_IS_REP0_LONG + (state << POS_BITS_MAX) + pos_state])) {
                    /* short rep: one byte at rep0 */
                    if (rep0 >= pos) return -1;
                    out[pos] = out[pos - rep0 - 1];
                    pos++;
                    state = state < 7 ? 9 : 11;
                    if (rc.bad) return -1;
                    continue;
                }
            } else {
                uint32_t d;
                if (!rc_bit(&rc, &P[P_IS_REP_G1 + state])) d = rep1;
                else {
                    if (!rc_bit(&rc, &P[P_IS_REP_G2 + state])) d = rep2;
                    else { d = rep3; rep3 = rep2; }
                    rep2 = rep1;
                }
                rep1 = rep0;
                rep0 = d;
            }
            len = len_dec(&rc, P + P_REP_LEN, pos_state);
            state = state < 7 ? 8 : 11;
        } else {
            uint32_t slot, ls;
            rep3 = rep2; rep2 = rep1; rep1 = rep0;
            len = len_dec(&rc, P + P_LEN, pos_state);
            state = state < 7 ? 7 : 10;
            ls = len < 3 ? len : 3;
            slot = tree(&rc, P + P_POS_SLOT + (ls << 6), 6);
            if (slot < 4) rep0 = slot;
            else {
                int nd = (int)(slot >> 1) - 1;
                uint32_t d = (2 | (slot & 1)) << nd;
                if (slot < END_POS_MODEL) d += tree_rev(&rc, P + P_POS + d - slot, nd);
                else {
                    d += rc_direct(&rc, nd - ALIGN_BITS) << ALIGN_BITS;
                    d += tree_rev(&rc, P + P_ALIGN, ALIGN_BITS);
                }
                rep0 = d;
            }
            if (rep0 == 0xFFFFFFFFu) return -1;          /* end marker before out_len */
        }
        len += MATCH_MIN;
        if (rc.bad || rep0 >= pos || len > out_len - pos) return -1;
        {
            unsigned char *o = out + pos;
            const unsigned char *s = o - rep0 - 1;
            uint32_t k;
            for (k = 0; k < len; k++) o[k] = s[k];      /* may overlap: byte by byte */
            pos += len;
        }
    }
    return rc.bad ? -1 : 0;
}
