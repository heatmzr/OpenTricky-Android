/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_pack_test.c -- reads from OTPK files (made by port/tools/otpack.py)
 * against their originals: the whole file in odd-sized pieces, then many
 * random reads (offset, length) across chunk ends, past the end, of 0 bytes;
 * then a damaged pack must fail cleanly, never crash.
 *
 *   cc -O1 -I port/src -I port/third_party/miniz port/tests/ot_pack_test.c \
 *      port/src/ot_pack.c port/src/ot_pack_fd.c port/src/ot_lzma.c port/third_party/miniz/miniz.c \
 *      -lpthread -o ot_pack_test
 *   ./ot_pack_test PACKED ORIGINAL [PACKED ORIGINAL ...]
 *   ./ot_pack_test --damaged PACKED
 *   ./ot_pack_test --fd PACKED ORIGINAL
 * --fd: the fd layer as kernel_file.c would use it (reads at the position,
 * seeks, size, a plain file passed through), then 4 threads reading random
 * ranges of one packed fd at once, and the time to read it all.
 */
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <io.h>
#define O_FLAGS (O_RDONLY | O_BINARY)
#else
#include <unistd.h>
#define O_FLAGS O_RDONLY
#endif
#include "ot_pack.h"
#include "ot_pack_fd.h"

static int s_fail;
#define CHECK(c, ...) do { if (!(c)) { s_fail++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static unsigned char *slurp(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (unsigned char *)malloc((size_t)*len + 1);
    if (b && fread(b, 1, (size_t)*len, f) != (size_t)*len) { free(b); b = NULL; }
    fclose(f);
    return b;
}

static unsigned rnd(void)
{
    static unsigned s = 12345u;
    s = s * 1103515245u + 12345u;
    return s >> 8;
}

static void one(const char *packed, const char *orig)
{
    long olen = 0;
    unsigned char *o = slurp(orig, &olen), *buf;
    int fd = open(packed, O_FLAGS), i;
    OtPack *p;
    int64_t pos = 0, got;
    if (!o || fd < 0) { CHECK(0, "cannot open %s / %s", packed, orig); return; }
    CHECK(ot_pack_is_packed(fd), "%s: no OTPK magic", packed);
    p = ot_pack_open_fd(fd);
    CHECK(p != NULL, "%s: does not open", packed);
    if (!p) { close(fd); free(o); return; }
    CHECK(ot_pack_size(p) == olen, "%s: size %lld, original %ld", packed, (long long)ot_pack_size(p), olen);
    buf = (unsigned char *)malloc(1 << 20);
    /* the whole file in odd pieces, as a stream reader would */
    while (pos < olen) {
        size_t want = 1 + rnd() % 70000u;
        got = ot_pack_pread(p, buf, want, pos);
        if (got <= 0 || memcmp(buf, o + pos, (size_t)got)) { CHECK(0, "%s: sequential read at %lld", packed, (long long)pos); break; }
        pos += got;
    }
    CHECK(ot_pack_pread(p, buf, 100, olen) == 0, "%s: read at the end is not 0", packed);
    CHECK(ot_pack_pread(p, buf, 0, 0) == 0, "%s: a read of 0 bytes is not 0", packed);
    CHECK(ot_pack_pread(p, buf, 10, -1) == -1, "%s: a negative offset is not an error", packed);
    /* random reads, some over chunk ends, some running past the end */
    for (i = 0; i < 4000 && olen > 0; i++) {
        int64_t off = (int64_t)(((unsigned long long)rnd() << 16 ^ rnd()) % (unsigned long long)olen);
        size_t want = i % 3 == 0 ? 1 + rnd() % 300000u : 1 + rnd() % 5000u;
        int64_t expect = off + (int64_t)want > olen ? olen - off : (int64_t)want;
        got = ot_pack_pread(p, buf, want, off);
        if (got != expect || memcmp(buf, o + off, (size_t)got)) {
            CHECK(0, "%s: random read %lld+%zu gave %lld", packed, (long long)off, want, (long long)got);
            break;
        }
    }
    printf("%s: %ld bytes checked\n", packed, olen);
    ot_pack_close(p);
    close(fd);
    free(buf);
    free(o);
}

/* the pack with bytes flipped in its data and its table: errors, no crash */
static void damaged(const char *packed)
{
    long len = 0;
    unsigned char *b = slurp(packed, &len), buf[4096];
    const char *tmp = "ot_pack_damaged.tmp";
    FILE *f;
    int fd, k;
    if (!b || len < 64) { CHECK(0, "%s: too small to damage", packed); free(b); return; }
    for (k = 0; k < 2; k++) {
        unsigned char *c = (unsigned char *)malloc((size_t)len);
        OtPack *p;
        long i;
        memcpy(c, b, (size_t)len);
        if (k == 0) for (i = len / 2; i < len / 2 + 64 && i < len; i++) c[i] ^= 0x5A;   /* the data */
        else c[24 + 8] ^= 0xFF;                                                         /* chunk 1's offset */
        f = fopen(tmp, "wb");
        fwrite(c, 1, (size_t)len, f);
        fclose(f);
        fd = open(tmp, O_FLAGS);
        p = ot_pack_open_fd(fd);
        if (p) {
            int64_t pos = 0, got;
            while ((got = ot_pack_pread(p, buf, sizeof buf, pos)) > 0) pos += got;
            ot_pack_close(p);
        }
        printf("damaged %s (%s): %s\n", packed, k ? "table" : "data", p ? "opened, read to the end or an error" : "refused");
        close(fd);
        free(c);
    }
    remove(tmp);
    free(b);
}

/* ---- the fd layer (ot_pack_fd.h) ---- */
static const unsigned char *s_orig;
static long s_olen;
static int s_tfd;

static void *reader(void *arg)
{
    unsigned s = (unsigned)(size_t)arg * 2654435761u + 1u;
    unsigned char *buf = (unsigned char *)malloc(200000);
    int i;
    for (i = 0; i < 3000 && buf; i++) {
        int64_t off, got, expect;
        size_t want;
        s = s * 1103515245u + 12345u; off = (int64_t)((s >> 4) % (unsigned)s_olen);
        s = s * 1103515245u + 12345u; want = 1 + (s >> 8) % 200000u;
        expect = off + (int64_t)want > s_olen ? s_olen - off : (int64_t)want;
        got = ot_packfd_read(s_tfd, buf, want, off);
        if (got != expect || memcmp(buf, s_orig + off, (size_t)got)) {
            CHECK(0, "thread %d: read %lld+%zu gave %lld", (int)(size_t)arg, (long long)off, want, (long long)got);
            break;
        }
    }
    free(buf);
    return NULL;
}

static void fdtest(const char *packed, const char *orig)
{
    long olen = 0;
    unsigned char *o = slurp(orig, &olen), *buf = (unsigned char *)malloc(1 << 20);
    int fd = open(packed, O_FLAGS), pfd = open(orig, O_FLAGS), i;
    int64_t pos = 0, got;
    pthread_t th[4];
    clock_t t0;
    if (!o || fd < 0 || pfd < 0 || olen < 200) { CHECK(0, "cannot use %s / %s", packed, orig); return; }
    CHECK(ot_packfd_attach(pfd) == 0, "a plain file was attached");
    CHECK(ot_packfd_read(pfd, buf, 10, 0) == -2 && ot_packfd_size(pfd) == -1
          && ot_packfd_seek(pfd, 0, SEEK_SET) == -2, "a plain file is not passed through");
    CHECK(ot_packfd_attach(fd) == 1 && ot_packfd_is(fd), "%s: does not attach", packed);
    CHECK(ot_packfd_attach(fd) == 1, "%s: attaching twice fails", packed);
    CHECK(ot_packfd_size(fd) == olen, "%s: size", packed);
    CHECK(ot_packfd_path_size(packed) == olen && ot_packfd_path_size(orig) == -1, "%s: size by name", packed);
    /* reads at the position, as read() without an offset */
    t0 = clock();
    while ((got = ot_packfd_read(fd, buf, 1 + rnd() % 70000u, -1)) > 0) {
        if (memcmp(buf, o + pos, (size_t)got)) { CHECK(0, "%s: position read at %lld", packed, (long long)pos); break; }
        pos += got;
    }
    printf("%s: %ld bytes read at the position in %.2f s\n", packed, olen, (double)(clock() - t0) / CLOCKS_PER_SEC);
    CHECK(pos == olen && got == 0, "%s: position reads stop at %lld, not the end", packed, (long long)pos);
    CHECK(ot_packfd_seek(fd, 0, SEEK_CUR) == olen, "%s: position after reading all", packed);
    CHECK(ot_packfd_seek(fd, -10, SEEK_END) == olen - 10, "%s: SEEK_END", packed);
    CHECK(ot_packfd_read(fd, buf, 100, -1) == 10 && !memcmp(buf, o + olen - 10, 10), "%s: the last 10 bytes", packed);
    CHECK(ot_packfd_seek(fd, -1, SEEK_SET) == -1, "%s: a negative seek is not refused", packed);
    CHECK(ot_packfd_seek(fd, 5, SEEK_SET) == 5 && ot_packfd_seek(fd, 7, SEEK_CUR) == 12, "%s: SEEK_SET / SEEK_CUR", packed);
    CHECK(ot_packfd_read(fd, buf, 4, -1) == 4 && !memcmp(buf, o + 12, 4)
          && ot_packfd_seek(fd, 0, SEEK_CUR) == 16, "%s: read after seek", packed);
    CHECK(ot_packfd_read(fd, buf, 4, 100) == 4 && ot_packfd_seek(fd, 0, SEEK_CUR) == 104,
          "%s: a read at an offset does not move the position", packed);
    /* 4 threads on one fd */
    s_orig = o; s_olen = olen; s_tfd = fd;
    t0 = clock();
    for (i = 0; i < 4; i++) pthread_create(&th[i], NULL, reader, (void *)(size_t)(i + 1));
    for (i = 0; i < 4; i++) pthread_join(th[i], NULL);
    printf("%s: 4 threads x 3000 random reads (%.2f s cpu)\n", packed, (double)(clock() - t0) / CLOCKS_PER_SEC);
    ot_packfd_detach(fd);
    CHECK(!ot_packfd_is(fd) && ot_packfd_read(fd, buf, 1, 0) == -2, "%s: still attached after detach", packed);
    ot_packfd_detach(fd);   /* twice: nothing */
    close(fd);
    close(pfd);
    free(buf);
    free(o);
}

int main(int argc, char **argv)
{
    int i;
    if (argc == 4 && !strcmp(argv[1], "--fd")) fdtest(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "--damaged")) damaged(argv[2]);
    else for (i = 1; i + 1 < argc; i += 2) one(argv[i], argv[i + 1]);
    printf("ot_pack: %d failure(s)\n", s_fail);
    return s_fail != 0;
}
