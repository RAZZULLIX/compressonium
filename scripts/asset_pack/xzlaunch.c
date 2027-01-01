// xz+BCJ self-extracting asset launcher (single or dual payload).
// Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
// SPDX-License-Identifier: GPL-3.0-or-later
// Layout: [ELF launcher][payload 0][optional payload 1][72-byte footer]
// Footer (little-endian):
//   magic[8] "XZLAUNCH"; u64 count; u64 off[2]; u64 psz[2]; u64 rsz[2];
//   u32 flags; u32 reserved.
// Role selection: default payload 0; environment XZLAUNCH_HELPER=1 selects
// payload 1 for the tiny helper dispatch script (variable is removed before
// exec). Wrapper payloads are unpacked to an O_TMPFILE in the launcher's own
// directory when possible so /proc/self/exe-relative asset discovery keeps
// working; other cases use memfd_create.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <lzma.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#define FOOTER_SIZE 72
#define MAX_PAYLOADS 2
static const char MAGIC[8] = {'X','Z','L','A','U','N','C','H'};

static uint64_t rd64(const unsigned char *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}
static int write_all(int fd, const unsigned char *buf, size_t n) {
    while (n) {
        ssize_t w = write(fd, buf, n);
        if (w < 0) { if (errno == EINTR) continue; return -1; }
        buf += w; n -= (size_t)w;
    }
    return 0;
}

int main(int argc, char **argv, char **envp) {
    (void)argc;
    char selfpath[4096];
    ssize_t sl = readlink("/proc/self/exe", selfpath, sizeof(selfpath) - 1);
    if (sl > 0) selfpath[sl] = '\0';
    int src = open("/proc/self/exe", O_RDONLY);
    if (src < 0) { perror("xzlaunch: open self"); return 127; }
    struct stat st;
    if (fstat(src, &st) != 0 || st.st_size < (off_t)FOOTER_SIZE) {
        fprintf(stderr, "xzlaunch: bad self size\n"); return 127;
    }
    unsigned char foot[FOOTER_SIZE];
    if (pread(src, foot, FOOTER_SIZE, st.st_size - FOOTER_SIZE) != FOOTER_SIZE ||
        memcmp(foot, MAGIC, 8) != 0) {
        fprintf(stderr, "xzlaunch: missing footer\n"); return 127;
    }
    const uint64_t count = rd64(foot + 8);
    const uint32_t flags = (uint32_t)foot[64] | ((uint32_t)foot[65] << 8) |
                          ((uint32_t)foot[66] << 16) | ((uint32_t)foot[67] << 24);
    if (count < 1 || count > MAX_PAYLOADS) {
        fprintf(stderr, "xzlaunch: bad payload count\n"); return 127;
    }
    uint64_t off[MAX_PAYLOADS], psz[MAX_PAYLOADS], rsz[MAX_PAYLOADS];
    for (int i = 0; i < MAX_PAYLOADS; ++i) {
        off[i] = rd64(foot + 16 + 8 * i);
        psz[i] = rd64(foot + 32 + 8 * i);
        rsz[i] = rd64(foot + 48 + 8 * i);
    }
    const char *hm = getenv("XZLAUNCH_HELPER");
    int idx = (hm && *hm && *hm != '0') ? 1 : 0;
    if ((uint64_t)idx >= count) {
        fprintf(stderr, "xzlaunch: helper payload unavailable\n"); return 127;
    }
    unsetenv("XZLAUNCH_HELPER");
    const uint64_t body = (uint64_t)st.st_size - FOOTER_SIZE;
    if (off[idx] > body || psz[idx] > body - off[idx]) {
        fprintf(stderr, "xzlaunch: payload out of range\n"); return 127;
    }

    // Wrapper role: prefer an O_TMPFILE in the launcher directory so the
    // unpacked wrapper keeps /proc/self/exe directory-based asset lookup.
    int out = -1;
    int is_tmpfile = 0;
    if (idx == 0 && (flags & 1u) && sl > 0) {
        char dir[4096];
        snprintf(dir, sizeof(dir), "%s", selfpath);
        char *slash = strrchr(dir, '/');
        if (slash) {
            *slash = '\0';
            if (dir[0] == '\0') strcpy(dir, "/");
            out = open(dir, O_TMPFILE | O_RDWR, 0700);
            if (out >= 0) is_tmpfile = 1;
        }
    }
    if (out < 0) {
        out = (int)syscall(SYS_memfd_create, "xzasset", 1u /* MFD_CLOEXEC */);
        if (out < 0) { perror("xzlaunch: memfd_create"); return 127; }
        (void)fchmod(out, 0700);
    }

    lzma_stream strm = LZMA_STREAM_INIT;
    lzma_ret lr = lzma_stream_decoder(&strm, UINT64_MAX, 0);
    if (lr != LZMA_OK) {
        fprintf(stderr, "xzlaunch: decoder init %d\n", (int)lr); return 127;
    }
    if (lseek(src, (off_t)off[idx], SEEK_SET) != (off_t)off[idx]) {
        perror("xzlaunch: lseek"); return 127;
    }
    uint64_t left = psz[idx], total_out = 0;
    unsigned char ibuf[65536], obuf[65536];
    lzma_action action = LZMA_RUN;
    lr = LZMA_OK;
    while (lr == LZMA_OK) {
        if (strm.avail_in == 0 && left > 0) {
            size_t want = left < sizeof(ibuf) ? (size_t)left : sizeof(ibuf);
            ssize_t r = read(src, ibuf, want);
            if (r < 0) { if (errno == EINTR) continue; perror("xzlaunch: read"); return 127; }
            if (r == 0) break;
            left -= (uint64_t)r;
            strm.next_in = ibuf;
            strm.avail_in = (size_t)r;
            if (left == 0) action = LZMA_FINISH;
        }
        strm.next_out = obuf;
        strm.avail_out = sizeof(obuf);
        lr = lzma_code(&strm, action);
        size_t have = sizeof(obuf) - strm.avail_out;
        if (have) {
            if (write_all(out, obuf, have) != 0) { perror("xzlaunch: write"); return 127; }
            total_out += have;
        }
        if (lr == LZMA_STREAM_END) break;
        if (lr != LZMA_OK) {
            fprintf(stderr, "xzlaunch: decode error %d\n", (int)lr); return 127;
        }
        if (strm.avail_in == 0 && left == 0) action = LZMA_FINISH;
    }
    lzma_end(&strm);
    if (lr != LZMA_STREAM_END || total_out != rsz[idx] || left != 0) {
        fprintf(stderr, "xzlaunch: incomplete payload (out=%llu want=%llu left=%llu)\n",
                (unsigned long long)total_out, (unsigned long long)rsz[idx],
                (unsigned long long)left);
        return 127;
    }
    close(src);
    int execfd = out;
    if (is_tmpfile) {
        char procfd[64];
        snprintf(procfd, sizeof(procfd), "/proc/self/fd/%d", out);
        int ro = open(procfd, O_RDONLY | O_CLOEXEC);
        if (ro < 0) { perror("xzlaunch: reopen tmpfile"); return 127; }
        close(out);
        execfd = ro;
    } else if (lseek(out, 0, SEEK_SET) < 0) {
        perror("xzlaunch: rewind"); return 127;
    }
    fexecve(execfd, argv, envp);
    perror("xzlaunch: fexecve");
    return 127;
}
