/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 heatmzr */
/*
 * ot_pack_fd -- packed files (ot_pack.h) behind plain file descriptors, so
 * the POSIX file code (xboxrecomp kernel_file.c) needs one short call at
 * each place it touches an fd: after open, in read, seek, size and close.
 * Every call on an fd that is not a packed file says so (-2 / 0) and the
 * caller carries on as before, so an unpacked install behaves as today.
 *
 * The fd keeps its own position for reads without an offset, as read()
 * would. Calls on different fds are independent; calls on one fd from
 * several threads are safe (the position is updated under a lock).
 */
#ifndef OT_PACK_FD_H
#define OT_PACK_FD_H

#include <stddef.h>
#include <stdint.h>

/* After a read-only open: if fd holds a pack, remember it (1); else 0. */
int ot_packfd_attach(int fd);

/* 1 if fd was attached. */
int ot_packfd_is(int fd);

/* Read len bytes at off (off < 0: at the fd's position, which then moves
 * on, as read() does). Bytes read, 0 at the end, -1 on error, -2 if fd is
 * not a pack. */
int64_t ot_packfd_read(int fd, void *buf, size_t len, int64_t off);

/* Move the fd's position (SEEK_SET / SEEK_CUR / SEEK_END): the new
 * position, -1 on a bad one, -2 if fd is not a pack. */
int64_t ot_packfd_seek(int fd, int64_t off, int whence);

/* The original (unpacked) size, or -1 if fd is not a pack. */
int64_t ot_packfd_size(int fd);

/* The original size of the file at path if it is a pack (for stat by
 * name), else -1. */
int64_t ot_packfd_path_size(const char *path);

/* Before close(fd): forget it (nothing if it was not attached). */
void ot_packfd_detach(int fd);

#endif
