/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_pack.c -- random-access reads from a chunked, deflate-compressed file
 * (format in ot_pack.h). Decompression: miniz's tinfl (third_party/miniz),
 * which needs miniz built without MINIZ_NO_INFLATE_APIS.
 */
#include "ot_pack.h"

#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "miniz.h"

#define PK_HEAD 24
#define PK_SLOTS 4      /* chunks kept per handle: a few streams in one file */
static const unsigned char k_magic[8] = { 'O', 'T', 'P', 'K', '1', 0, 0, 0 };

struct OtPack {
    int              fd;
    uint64_t         size;
    uint32_t         chunk, n;
    uint64_t        *off;        /* n + 1 */
    struct {                     /* the last chunks decompressed */
        unsigned char *plain;
        int64_t        idx;      /* -1 = empty */
        uint32_t       len;
        uint32_t       used;     /* for least recently used */
    } slot[PK_SLOTS];
    uint32_t         tick;
    unsigned char   *packed;     /* a chunk as stored */
    pthread_mutex_t  lock;
};

/* exactly len bytes at off, or -1 */
static int read_at(int fd, void *buf, size_t len, uint64_t off)
{
    unsigned char *b = (unsigned char *)buf;
    while (len) {
#ifdef _WIN32
        long n;
        if (_lseeki64(fd, (__int64)off, SEEK_SET) < 0) return -1;   /* under the handle's lock */
        n = _read(fd, b, (unsigned)(len > 0x40000000u ? 0x40000000u : len));
#else
        ssize_t n = pread(fd, b, len, (off_t)off);
#endif
        if (n <= 0) return -1;
        b += n; off += (uint64_t)n; len -= (size_t)n;
    }
    return 0;
}

static uint64_t le64(const unsigned char *b)
{
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; i--) v = v << 8 | b[i];
    return v;
}

static uint32_t le32(const unsigned char *b)
{
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

int ot_pack_is_packed(int fd)
{
    unsigned char m[8];
    return read_at(fd, m, 8, 0) == 0 && !memcmp(m, k_magic, 8);
}

OtPack *ot_pack_open_fd(int fd)
{
    unsigned char h[PK_HEAD], *raw = NULL;
    OtPack *p = NULL;
    uint64_t size, need, last_end, i;
    uint32_t chunk, n, max_stored = 0;
    if (read_at(fd, h, PK_HEAD, 0) || memcmp(h, k_magic, 8)) return NULL;
    size = le64(h + 8);
    chunk = le32(h + 16);
    n = le32(h + 20);
    /* sane: chunks of 4 KiB .. 16 MiB, exactly enough of them for the size */
    if (chunk < 4096u || chunk > (16u << 20) || (uint64_t)n != (size + chunk - 1) / chunk) return NULL;
    need = 8u * ((uint64_t)n + 1);
    if (!(raw = (unsigned char *)malloc((size_t)need)) || read_at(fd, raw, (size_t)need, PK_HEAD)) goto fail;
    if (!(p = (OtPack *)calloc(1, sizeof *p)) || !(p->off = (uint64_t *)malloc((size_t)need))) goto fail;
    last_end = PK_HEAD + need;
    for (i = 0; i <= n; i++) {
        p->off[i] = le64(raw + 8 * i);
        if (p->off[i] < last_end) goto fail;                 /* in order, after the table */
        if (i) {
            uint64_t len = p->off[i] - p->off[i - 1], plain = i < n ? chunk : size - (uint64_t)chunk * (n - 1);
            if (len > plain || len == 0) goto fail;          /* never bigger than stored */
            if (len > max_stored) max_stored = (uint32_t)len;
        }
        last_end = p->off[i];
    }
    if (n == 0 && p->off[0] != PK_HEAD + need) goto fail;
    free(raw);
    raw = NULL;
    p->fd = fd;
    p->size = size;
    p->chunk = chunk;
    p->n = n;
    for (i = 0; i < PK_SLOTS; i++) {
        p->slot[i].idx = -1;
        if (!(p->slot[i].plain = (unsigned char *)malloc(chunk))) goto fail;
    }
    if (!(p->packed = (unsigned char *)malloc(max_stored ? max_stored : 1))) goto fail;
    pthread_mutex_init(&p->lock, NULL);
    return p;
fail:
    free(raw);
    if (p) {
        free(p->off);
        for (i = 0; i < PK_SLOTS; i++) free(p->slot[i].plain);
        free(p->packed);
        free(p);
    }
    return NULL;
}

int64_t ot_pack_size(const OtPack *p) { return p ? (int64_t)p->size : -1; }

/* the slot holding chunk c, decompressing it into the least recently used
 * slot if no slot has it; -1 on an error (lock held) */
static int load(OtPack *p, uint64_t c)
{
    uint64_t at = p->off[c], len = p->off[c + 1] - at;
    uint32_t plain = c + 1 < p->n ? p->chunk : (uint32_t)(p->size - (uint64_t)p->chunk * (p->n - 1));
    int s, old = 0;
    for (s = 0; s < PK_SLOTS; s++) {
        if (p->slot[s].idx == (int64_t)c) { p->slot[s].used = ++p->tick; return s; }
        if (p->slot[s].idx < 0 || (p->slot[old].idx >= 0 && p->slot[s].used < p->slot[old].used)) old = s;
    }
    s = old;
    p->slot[s].idx = -1;
    if (len == plain) {                                      /* stored as is */
        if (read_at(p->fd, p->slot[s].plain, (size_t)len, at)) return -1;
    } else {
        size_t got;
        if (read_at(p->fd, p->packed, (size_t)len, at)) return -1;
        got = tinfl_decompress_mem_to_mem(p->slot[s].plain, plain, p->packed, (size_t)len, 0);
        if (got != plain) return -1;                         /* TINFL_DECOMPRESS_MEM_TO_MEM_FAILED or short */
    }
    p->slot[s].idx = (int64_t)c;
    p->slot[s].len = plain;
    p->slot[s].used = ++p->tick;
    return s;
}

int64_t ot_pack_pread(OtPack *p, void *buf, size_t len, int64_t off)
{
    unsigned char *out = (unsigned char *)buf;
    uint64_t pos, end;
    int64_t done = 0;
    if (!p || off < 0) return -1;
    if ((uint64_t)off >= p->size || !len) return 0;
    pos = (uint64_t)off;
    end = pos + len > p->size ? p->size : pos + len;
    pthread_mutex_lock(&p->lock);
    while (pos < end) {
        uint64_t c = pos / p->chunk, in = pos - c * p->chunk, take;
        int s = load(p, c);
        if (s < 0) { pthread_mutex_unlock(&p->lock); return -1; }
        take = p->slot[s].len - in;
        if (take > end - pos) take = end - pos;
        memcpy(out + done, p->slot[s].plain + in, (size_t)take);
        done += (int64_t)take;
        pos += take;
    }
    pthread_mutex_unlock(&p->lock);
    return done;
}

void ot_pack_close(OtPack *p)
{
    int s;
    if (!p) return;
    pthread_mutex_destroy(&p->lock);
    free(p->off);
    for (s = 0; s < PK_SLOTS; s++) free(p->slot[s].plain);
    free(p->packed);
    free(p);
}
