/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_pack_fd.c -- packed files behind file descriptors (ot_pack_fd.h).
 * A small table of attached fds; the game opens a handful of .big files,
 * so a linear search is enough.
 */
#include "ot_pack_fd.h"
#include "ot_pack.h"

#include <fcntl.h>
#include <stdio.h>
#include <pthread.h>
#ifdef _WIN32
#include <io.h>
#define PFD_OPEN_FLAGS (O_RDONLY | O_BINARY)
#else
#include <unistd.h>
#define PFD_OPEN_FLAGS O_RDONLY
#endif

#define PFD_MAX 64

typedef struct {
    int      fd;          /* -1 = free */
    OtPack  *p;
    int64_t  pos;
} PackFd;

static PackFd          s_tab[PFD_MAX];
static int             s_init;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

static void init_locked(void)
{
    int i;
    if (s_init) return;
    for (i = 0; i < PFD_MAX; i++) s_tab[i].fd = -1;
    s_init = 1;
}

/* under s_lock */
static PackFd *find_locked(int fd)
{
    int i;
    init_locked();
    if (fd < 0) return NULL;
    for (i = 0; i < PFD_MAX; i++)
        if (s_tab[i].fd == fd) return &s_tab[i];
    return NULL;
}

int ot_packfd_attach(int fd)
{
    OtPack *p;
    int i, ok = 0;
    if (fd < 0 || !ot_pack_is_packed(fd)) return 0;
    p = ot_pack_open_fd(fd);
    if (!p) {
        fprintf(stderr, "[pack] fd %d looks packed but its table is damaged\n", fd);
        return 0;
    }
    pthread_mutex_lock(&s_lock);
    if (find_locked(fd)) {                     /* attached twice: keep the first */
        pthread_mutex_unlock(&s_lock);
        ot_pack_close(p);
        return 1;
    }
    for (i = 0; i < PFD_MAX; i++)
        if (s_tab[i].fd < 0) {
            s_tab[i].fd = fd;
            s_tab[i].p = p;
            s_tab[i].pos = 0;
            ok = 1;
            break;
        }
    pthread_mutex_unlock(&s_lock);
    if (!ok) {
        fprintf(stderr, "[pack] more than %d packed files open\n", PFD_MAX);
        ot_pack_close(p);
    }
    return ok;
}

int ot_packfd_is(int fd)
{
    int r;
    pthread_mutex_lock(&s_lock);
    r = find_locked(fd) != NULL;
    pthread_mutex_unlock(&s_lock);
    return r;
}

int64_t ot_packfd_read(int fd, void *buf, size_t len, int64_t off)
{
    PackFd *e;
    OtPack *p;
    int64_t at, got;
    pthread_mutex_lock(&s_lock);
    e = find_locked(fd);
    if (!e) { pthread_mutex_unlock(&s_lock); return -2; }
    p = e->p;
    if (off >= 0) {
        at = off;
        e->pos = off;          /* read() after lseek(): the position follows */
    } else {
        at = e->pos;
    }
    /* reserve the range now, so two threads reading at the position do not
     * both get the same bytes; corrected below if the read comes up short */
    e->pos = at + (int64_t)len;
    pthread_mutex_unlock(&s_lock);

    got = ot_pack_pread(p, buf, len, at);

    pthread_mutex_lock(&s_lock);
    e = find_locked(fd);
    if (e && e->p == p && e->pos == at + (int64_t)len)
        e->pos = at + (got > 0 ? got : 0);
    pthread_mutex_unlock(&s_lock);
    return got;
}

int64_t ot_packfd_seek(int fd, int64_t off, int whence)
{
    PackFd *e;
    int64_t base, np;
    pthread_mutex_lock(&s_lock);
    e = find_locked(fd);
    if (!e) { pthread_mutex_unlock(&s_lock); return -2; }
    base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? e->pos
         : whence == SEEK_END ? ot_pack_size(e->p) : -1;
    if (base < 0 || base + off < 0) { pthread_mutex_unlock(&s_lock); return -1; }
    np = base + off;
    e->pos = np;
    pthread_mutex_unlock(&s_lock);
    return np;
}

int64_t ot_packfd_size(int fd)
{
    PackFd *e;
    int64_t s;
    pthread_mutex_lock(&s_lock);
    e = find_locked(fd);
    s = e ? ot_pack_size(e->p) : -1;
    pthread_mutex_unlock(&s_lock);
    return s;
}

int64_t ot_packfd_path_size(const char *path)
{
    int fd;
    int64_t s = -1;
    OtPack *p;
    if (!path) return -1;
    fd = open(path, PFD_OPEN_FLAGS);
    if (fd < 0) return -1;
    if (ot_pack_is_packed(fd) && (p = ot_pack_open_fd(fd)) != NULL) {
        s = ot_pack_size(p);
        ot_pack_close(p);
    }
    close(fd);
    return s;
}

void ot_packfd_detach(int fd)
{
    PackFd *e;
    OtPack *p = NULL;
    pthread_mutex_lock(&s_lock);
    e = find_locked(fd);
    if (e) { p = e->p; e->fd = -1; e->p = NULL; }
    pthread_mutex_unlock(&s_lock);
    if (p) ot_pack_close(p);
}
