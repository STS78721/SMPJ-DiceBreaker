// From MacNativeGames games/totk/runtime/romfs_path.h @ b75be8cf (MIT, Copyright (c) 2026 MacNativeGames
// contributors).
// RomFS path validation shared by the runtime (romfs.c) and its probe (fs_host.c probe_fs).
#pragma once
#include <stddef.h>
#include <string.h>

// A RomFS-relative path: non-empty, no leading '/', no '\', no empty, "." or ".." component.
static inline int romfs_path_valid_relative(const char *path) {
    if (!path || !*path || *path == '/' || strchr(path, '\\')) return 0;
    for (const char *part = path; *part;) {
        const char *end = strchr(part, '/');
        size_t size = end ? (size_t)(end - part) : strlen(part);
        if (!size || (size == 1 && part[0] == '.') || (size == 2 && part[0] == '.' && part[1] == '.')) return 0;
        if (!end) break;
        part = end + 1;
    }
    return 1;
}

// "<mount>:/<path>" -> "<path>", or NULL. Audio stream requests join a mount root and a leading-slash resource,
// producing "content://Sound/...": repeated root separators are skipped; traversal, backslashes and empty interior
// components are still rejected.
static inline const char *romfs_path_relative(const char *mount, const char *path) {
    if (!mount || !*mount || !path) return NULL;
    size_t size = strlen(mount);
    if (strncmp(path, mount, size) || path[size] != ':' || path[size + 1] != '/') return NULL;
    path += size + 2;
    while (*path == '/') ++path;
    return romfs_path_valid_relative(path) ? path : NULL;
}

// Normalize "<mount>:/<path>" into `buf[0..cap-1]`, collapsing consecutive '/' and single-dot '/./' segments
// (e.g. "AoC0001:/./Archive/foo" -> "Archive/foo") while rejecting '..', backslashes and trailing slashes.
// Returns `buf` or NULL.
static inline const char *romfs_path_norm(const char *mount, const char *path, char *buf, size_t cap) {
    if (!mount || !*mount || !path || !buf || !cap) return NULL;
    size_t size = strlen(mount);
    if (strncmp(path, mount, size) || path[size] != ':' || path[size + 1] != '/') return NULL;
    const char *src = path + size + 2;
    size_t n = 0;
    while (*src) {
        while (*src == '/') ++src;
        if (!*src) break;
        const char *seg_end = strchr(src, '/');
        size_t slen = seg_end ? (size_t)(seg_end - src) : strlen(src);
        if (slen == 1 && src[0] == '.') {
            src += slen;
            continue;
        }
        if (n > 0) {
            if (n + 1 >= cap) return NULL;
            buf[n++] = '/';
        }
        if (n + slen >= cap) return NULL;
        memcpy(buf + n, src, slen);
        n += slen;
        src += slen;
    }
    buf[n] = 0;
    if (!n) return NULL;
    return romfs_path_valid_relative(buf) ? buf : NULL;
}

// Same as romfs_path_norm, but allows an empty result for directory roots like "AoC0001:/" or "AoC0001:/./".
static inline int romfs_dir_norm(const char *mount, const char *path, char *buf, size_t cap) {
    if (!mount || !*mount || !path || !buf || !cap) return 0;
    size_t size = strlen(mount);
    if (strncmp(path, mount, size) || path[size] != ':' || path[size + 1] != '/') return 0;
    const char *src = path + size + 2;
    size_t n = 0;
    while (*src) {
        while (*src == '/') ++src;
        if (!*src) break;
        const char *seg_end = strchr(src, '/');
        size_t slen = seg_end ? (size_t)(seg_end - src) : strlen(src);
        if (slen == 1 && src[0] == '.') {
            src += slen;
            continue;
        }
        if (n > 0) {
            if (n + 1 >= cap) return 0;
            buf[n++] = '/';
        }
        if (n + slen >= cap) return 0;
        memcpy(buf + n, src, slen);
        n += slen;
        src += slen;
    }
    buf[n] = 0;
    return n == 0 || romfs_path_valid_relative(buf);
}
