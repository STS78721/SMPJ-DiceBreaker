// Adapted from MacNativeGames games/totk/runtime/romfs.c @ b75be8cf (MIT, Copyright (c) 2026 MacNativeGames
// contributors).
// The add-on content RomFS: supports TOTKRFS1 (packed aoc-<index>/romfs.bin), TOTKRFS2 (zero-copy direct-NUP
// pointing straight into the user's .nup archive with optional zstd decode), and TOTKRFS3 (zero-copy loose folder).
// Discovered as <exe folder>/aoc-<index>/ at first use and parsed at runtime.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

#include "aoc_romfs.h"
#include "fs.h"
#include "host.h"
#include "platform/platform.h"
#include "romfs_path.h"

typedef struct { uint64_t offset, size; uint32_t name, len; } RowV1;
typedef struct {
    uint64_t offset, size, stored_size;
    uint32_t name;
    uint16_t len;
    uint8_t codec, pad;
} RowV2;
typedef struct { uint64_t size; uint32_t name, len; } RowV3;
typedef struct { uint64_t offset, size, stored_size; uint32_t name, len; uint8_t codec; } Row;

enum { AOC_SLOTS = 256 };

static char aoc_root[1800];             // the exe's folder: where aoc-<index> directories are looked for
static uint32_t aoc_ids[AOC_MAX];
static int aoc_n;
static PlatMutex lock = PLAT_MUTEX_INIT;

// The mounted add-on content.
static char mount_name[32];
static uint32_t mount_index;
static uint8_t *idx;                    // the index bytes, read once at mount
static size_t idx_size;
static int aoc_fmt;                     // 1=TOTKRFS1, 2=TOTKRFS2 (direct-NUP), 3=TOTKRFS3 (loose dir)
static uint64_t rows, strings_off;
static char aoc_image_file[2048];
static char aoc_loose_root[2048];
static PlatFile *image;
static uint64_t handles[AOC_SLOTS];     // index row + 1; 0: free
static PlatFile *handle_file[AOC_SLOTS]; // open loose file handle (TOTKRFS3)
static uint8_t *handle_zbuf[AOC_SLOTS]; // decompressed buffer (TOTKRFS2 CODEC_ZSTD)
static uint64_t handle_size[AOC_SLOTS]; // actual size for zbuf / loose file

static Row row(uint64_t i) {
    if (aoc_fmt == 3) {
        RowV3 v3;
        memcpy(&v3, idx + 48 + i * 16, 16);
        return (Row){0, v3.size, v3.size, v3.name, v3.len, 0};
    }
    if (aoc_fmt == 2) {
        RowV2 v2;
        memcpy(&v2, idx + 72 + i * 32, 32);
        return (Row){v2.offset, v2.size, v2.stored_size, v2.name, v2.len, v2.codec};
    }
    RowV1 v1;
    memcpy(&v1, idx + 24 + i * 24, 24);
    return (Row){v1.offset, v1.size, v1.size, v1.name, v1.len, 0};
}

static const char *row_name(Row r) { return (const char *)idx + strings_off + r.name; }

static int ends_with_nup(const char *s) {
    size_t n = s ? strlen(s) : 0;
    return n >= 4 && !strcasecmp(s + n - 4, ".nup");
}

static uint64_t lower_bound(const char *prefix, size_t n, int *matches) {
    uint64_t lo = 0, hi = rows;
    while (lo < hi) {
        uint64_t mid = lo + (hi - lo) / 2;
        if (strncmp(row_name(row(mid)), prefix, n) < 0) lo = mid + 1;
        else hi = mid;
    }
    *matches = lo < rows && !strncmp(row_name(row(lo)), prefix, n) && row(lo).len > n;
    return lo;
}

static uint64_t find(const char *path) {
    uint64_t lo = 0, hi = rows;
    while (lo < hi) {
        uint64_t mid = lo + (hi - lo) / 2;
        int c = strcmp(path, row_name(row(mid)));
        if (!c) return mid;
        if (c < 0) hi = mid;
        else lo = mid + 1;
    }
    return UINT64_MAX;
}

static int index_is_self_contained(const char *idx_path) {
    PlatFile *f = plat_file_open(idx_path);
    if (!f) return 0;
    uint8_t magic[8] = {0};
    int64_t got = plat_file_pread(f, magic, 8, 0);
    plat_file_close(f);
    return got == 8 && (!memcmp(magic, "TOTKRFS2", 8) || !memcmp(magic, "TOTKRFS3", 8));
}

static void scan_once(void *param) {
    (void)param;
    char exe[1600];
    if (!plat_exe_path(exe, sizeof exe)) {
        rt_log("aoc: no executable path; add-on content unavailable");
        return;
    }
    char *cut = plat_last_sep(exe);
    if (!cut) return;
    *cut = 0;
    snprintf(aoc_root, sizeof aoc_root, "%s", exe);
    char idx_path[1900], bin_path[1900];
    for (uint32_t i = 0; i < AOC_MAX && aoc_n < AOC_MAX; i++) {
        snprintf(idx_path, sizeof idx_path, "%s/aoc-%u/aoc-index.bin", aoc_root, i);
        if (!plat_file_exists(idx_path)) continue;
        snprintf(bin_path, sizeof bin_path, "%s/aoc-%u/romfs.bin", aoc_root, i);
        if (!plat_file_exists(bin_path) && !index_is_self_contained(idx_path)) continue;
        aoc_ids[aoc_n++] = i;
    }
    rt_log("aoc: %d add-on content%s next to the executable", aoc_n, aoc_n == 1 ? "" : "s");
}

static void scan(void) {
    static PlatOnce once = PLAT_ONCE_INIT;
    plat_once(&once, scan_once, NULL);
}

uint32_t aoc_count(void) {
    scan();
    return (uint32_t)aoc_n;
}

uint32_t aoc_list(uint32_t *out, int offset, int count) {
    scan();
    if (!out || offset < 0 || count < 0) return 0;
    int n = 0;
    for (int i = offset; i < aoc_n && n < count; i++) out[n++] = aoc_ids[i];
    return (uint32_t)n;
}

const char *aoc_image_path(uint32_t index) {
    static char path[2048];
    scan();
    for (int i = 0; i < aoc_n; i++) {
        if (aoc_ids[i] == index) {
            snprintf(path, sizeof path, "%s/aoc-%u/romfs.bin", aoc_root, index);
            if (plat_file_exists(path)) return path;
            if (aoc_image_file[0]) return aoc_image_file;
            return path;
        }
    }
    return NULL;
}

static int owns_locked(const char *path) {
    size_t n = strlen(mount_name);
    return n && path && !strncmp(path, mount_name, n) && path[n] == ':';
}

int aoc_owns(const char *path) {
    plat_mutex_lock_shared(&lock);
    int r = owns_locked(path);
    plat_mutex_unlock_shared(&lock);
    return r;
}

int aoc_handle(uint64_t h) { return h > AOC_HANDLE_BASE && h < AOC_HANDLE_BASE + AOC_SLOTS; }

static void close_all_handles_locked(void) {
    for (int j = 0; j < AOC_SLOTS; j++) {
        if (handle_file[j]) { plat_file_close(handle_file[j]); handle_file[j] = NULL; }
        if (handle_zbuf[j]) { free(handle_zbuf[j]); handle_zbuf[j] = NULL; }
        handles[j] = 0;
        handle_size[j] = 0;
    }
}

static void mount_fail(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));
static void mount_fail(const char *fmt, ...) {
    char msg[320];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    close_all_handles_locked();
    if (image) plat_file_close(image);
    image = NULL;
    free(idx);
    idx = NULL;
    rows = strings_off = 0;
    aoc_fmt = 0;
    plat_mutex_unlock(&lock);
    rt_fatal("aoc: %s", msg);
}
#define mneed(c, m) do { if (!(c)) mount_fail("%s", m); } while (0)
#define mfatal(...) mount_fail(__VA_ARGS__)

uint32_t aoc_mount(const char *name, uint32_t index) {
    if (!name || !*name || !romfs_path_valid_relative(name) || strlen(name) >= sizeof mount_name) return FS_R_INVALID;
    scan();
    int present = 0;
    for (int i = 0; i < aoc_n; i++)
        if (aoc_ids[i] == index) present = 1;
    if (!present) return FS_R_PATH_NOT_FOUND;
    plat_mutex_lock(&lock);
    if (*mount_name) {
        int same = mount_index == index && !strcmp(mount_name, name);
        plat_mutex_unlock(&lock);
        return same ? 0 : FS_R_ALREADY_EXISTS;
    }
    char path[2048];
    snprintf(path, sizeof path, "%s/aoc-%u/aoc-index.bin", aoc_root, index);
    uint64_t size = 0;
    idx = plat_file_read(path, &size);
    if (!idx) mfatal("add-on content %u has no readable index %s", index, path);
    mneed(size >= 24 && size < (64 << 20), "index size");
    idx_size = (size_t)size;
    aoc_image_file[0] = 0;
    aoc_loose_root[0] = 0;

    if (!memcmp(idx, "TOTKRFS2", 8)) {
        mneed(idx_size >= 72, "v2 index size");
        aoc_fmt = 2;
        uint64_t v2_nup_size = 0;
        uint8_t v2_toc_sha[32];
        uint32_t v2_path_len = 0, v2_flags = 0;
        memcpy(&rows, idx + 8, 8);
        memcpy(&strings_off, idx + 16, 8);
        memcpy(&v2_nup_size, idx + 24, 8);
        memcpy(v2_toc_sha, idx + 32, 32);
        memcpy(&v2_path_len, idx + 64, 4);
        memcpy(&v2_flags, idx + 68, 4);
        mneed(rows < 1000000 && strings_off == 72 + rows * 32 && strings_off <= idx_size &&
              v2_path_len <= idx_size - strings_off && v2_flags == 0, "v2 index layout");
        const char *emb = (v2_path_len > 1 && idx[strings_off + v2_path_len - 1] == 0)
                              ? (const char *)(idx + strings_off)
                              : NULL;
        const char *cfg_rom = rt_config()->romfs;
        image = NULL;
        if (cfg_rom && *cfg_rom && ends_with_nup(cfg_rom)) {
            image = plat_file_open(cfg_rom);
            if (image) snprintf(aoc_image_file, sizeof aoc_image_file, "%s", cfg_rom);
        }
        if (!image && emb && *emb) {
            image = plat_file_open(emb);
            if (image) snprintf(aoc_image_file, sizeof aoc_image_file, "%s", emb);
        }
        if (!image && emb && *emb) {
            const char *base = plat_last_sep(emb);
            base = base ? base + 1 : emb;
            char sibling[2100];
            if (snprintf(sibling, sizeof sibling, "%s/%s", aoc_root, base) < (int)sizeof sibling) {
                image = plat_file_open(sibling);
                if (image) snprintf(aoc_image_file, sizeof aoc_image_file, "%s", sibling);
            }
        }
        if (!image) mfatal("direct-NUP add-on content %u missing .nup (%s)", index, emb ? emb : "(unset)");
        PlatFileId id;
        mneed(plat_file_id(image, &id) && id.size == v2_nup_size && id.size >= 0x80, "v2 nup size");
        uint8_t sb[0x80];
        mneed(plat_file_pread(image, sb, sizeof sb, 0) == (int64_t)sizeof sb, "v2 superblock read");
        mneed(!memcmp(sb, "NUP\x01", 4) && !memcmp(sb + 24, v2_toc_sha, 32), "v2 nup TOC mismatch");
        const char *previous = NULL;
        for (uint64_t i = 0; i < rows; i++) {
            Row r = row(i);
            mneed(r.codec <= 1 && (r.codec != 0 || r.stored_size == r.size) &&
                  r.offset <= id.size && r.stored_size <= id.size - r.offset &&
                  r.name < idx_size - strings_off && r.len > 1 && r.len <= idx_size - strings_off - r.name &&
                  row_name(r)[r.len - 1] == 0 && strlen(row_name(r)) == r.len - 1,
                  "v2 index row");
            mneed(!previous || strcmp(previous, row_name(r)) < 0, "sorted paths");
            previous = row_name(r);
        }
        snprintf(path, sizeof path, "%s (direct-NUP TOTKRFS2)", aoc_image_file);
    } else if (!memcmp(idx, "TOTKRFS3", 8)) {
        mneed(idx_size >= 48, "v3 index size");
        aoc_fmt = 3;
        uint32_t v3_path_len = 0, v3_flags = 0;
        memcpy(&rows, idx + 8, 8);
        memcpy(&strings_off, idx + 16, 8);
        memcpy(&v3_path_len, idx + 32, 4);
        memcpy(&v3_flags, idx + 36, 4);
        mneed(rows < 1000000 && strings_off == 48 + rows * 16 && strings_off <= idx_size &&
              v3_path_len > 1 && v3_path_len <= idx_size - strings_off &&
              idx[strings_off + v3_path_len - 1] == 0 && v3_flags == 0, "v3 index layout");
        snprintf(aoc_loose_root, sizeof aoc_loose_root, "%s", (const char *)(idx + strings_off));
        snprintf(aoc_image_file, sizeof aoc_image_file, "%s", aoc_loose_root);
        const char *previous = NULL;
        for (uint64_t i = 0; i < rows; i++) {
            Row r = row(i);
            mneed(r.name < idx_size - strings_off && r.len > 1 && r.len <= idx_size - strings_off - r.name &&
                  row_name(r)[r.len - 1] == 0 && strlen(row_name(r)) == r.len - 1,
                  "v3 index row");
            mneed(!previous || strcmp(previous, row_name(r)) < 0, "sorted paths");
            previous = row_name(r);
        }
        snprintf(path, sizeof path, "%s (loose TOTKRFS3)", aoc_loose_root);
    } else {
        mneed(!memcmp(idx, "TOTKRFS1", 8), "index format");
        aoc_fmt = 1;
        memcpy(&rows, idx + 8, 8);
        memcpy(&strings_off, idx + 16, 8);
        mneed(rows < 1000000 && strings_off == 24 + rows * 24 && strings_off < idx_size, "index layout");
        snprintf(path, sizeof path, "%s/aoc-%u/romfs.bin", aoc_root, index);
        snprintf(aoc_image_file, sizeof aoc_image_file, "%s", path);
        image = plat_file_open(path);
        if (!image) mfatal("add-on content %u has no readable image %s", index, path);
        PlatFileId id;
        mneed(plat_file_id(image, &id), "image size");
        const char *previous = NULL;
        for (uint64_t i = 0; i < rows; i++) {
            Row r = row(i);
            mneed(r.offset <= id.size && r.size <= id.size - r.offset &&
                  r.name < idx_size - strings_off && r.len > 1 && r.len <= idx_size - strings_off - r.name &&
                  row_name(r)[r.len - 1] == 0 && strlen(row_name(r)) == r.len - 1,
                  "index row");
            mneed(!previous || strcmp(previous, row_name(r)) < 0, "sorted paths");
            previous = row_name(r);
        }
    }

    close_all_handles_locked();
    mount_index = index;
    snprintf(mount_name, sizeof mount_name, "%s", name);
    plat_mutex_unlock(&lock);
    rt_log("fs mount %s: -> add-on content %u, %llu files, %s", name, index, (unsigned long long)rows, path);
    return 0;
}

uint32_t aoc_unmount(const char *name) {
    if (!name) return FS_R_INVALID;
    plat_mutex_lock(&lock);
    if (!*mount_name || strcmp(name, mount_name)) {
        plat_mutex_unlock(&lock);
        return FS_R_INVALID;
    }
    close_all_handles_locked();
    if (image) plat_file_close(image);
    image = NULL;
    free(idx);
    idx = NULL;
    rows = strings_off = 0;
    aoc_fmt = 0;
    *mount_name = 0;
    plat_mutex_unlock(&lock);
    rt_log("fs unmount %s: add-on content", name);
    return 0;
}

static uint8_t *aoc_decompress_zstd_locked(Row r) {
    if (r.size == 0) return calloc(1, 1);
    uint8_t *cmp = malloc((size_t)(r.stored_size ? r.stored_size : 1));
    if (!cmp) rt_fatal("aoc: zstd compressed buffer");
    uint64_t done = 0;
    while (done < r.stored_size) {
        uint32_t chunk = r.stored_size - done > (1u << 20) ? (1u << 20) : (uint32_t)(r.stored_size - done);
        int64_t got = plat_file_pread(image, cmp + done, chunk, r.offset + done);
        if (got <= 0) rt_fatal("aoc: zstd read failure at %#llx", (unsigned long long)(r.offset + done));
        done += (uint64_t)got;
    }
    uint8_t *out = malloc((size_t)r.size);
    if (!out) rt_fatal("aoc: zstd output buffer");
    size_t dec = ZSTD_decompress(out, (size_t)r.size, cmp, (size_t)r.stored_size);
    free(cmp);
    if (ZSTD_isError(dec) || dec != (size_t)r.size)
        rt_fatal("aoc: direct-NUP zstd decode failed (%s)", ZSTD_getErrorName(dec));
    return out;
}

uint32_t aoc_open(uint64_t *out, const char *path, int mode) {
    if (!out) return FS_R_INVALID;
    fs_trace("aoc", path);
    plat_mutex_lock(&lock);
    if (!owns_locked(path)) {
        plat_mutex_unlock(&lock);
        return FS_R_INVALID;
    }
    if (mode != FS_OPEN_READ) {
        plat_mutex_unlock(&lock);
        return FS_R_UNSUPPORTED_OPEN;
    }
    char norm[4096];
    const char *p = romfs_path_norm(mount_name, path, norm, sizeof norm);
    uint64_t i = p ? find(p) : UINT64_MAX;
    if (i == UINT64_MAX) {
        plat_mutex_unlock(&lock);
        return FS_R_PATH_NOT_FOUND;
    }
    Row r = row(i);
    PlatFile *lf = NULL;
    uint8_t *zb = NULL;
    uint64_t fsz = r.size;
    if (aoc_fmt == 3) {
        char fullp[4200];
        if (snprintf(fullp, sizeof fullp, "%s/%s", aoc_loose_root, row_name(r)) >= (int)sizeof fullp) {
            plat_mutex_unlock(&lock);
            return FS_R_PATH_NOT_FOUND;
        }
        lf = plat_file_open(fullp);
        if (!lf) {
            plat_mutex_unlock(&lock);
            return FS_R_PATH_NOT_FOUND;
        }
        PlatFileId lid;
        if (plat_file_id(lf, &lid)) fsz = lid.size;
    } else if (aoc_fmt == 2 && r.codec == 1) {
        zb = aoc_decompress_zstd_locked(r);
    }
    for (int j = 1; j < AOC_SLOTS; j++)
        if (!handles[j]) {
            handles[j] = i + 1;
            handle_file[j] = lf;
            handle_zbuf[j] = zb;
            handle_size[j] = fsz;
            *out = AOC_HANDLE_BASE + (uint64_t)j;
            plat_mutex_unlock(&lock);
            return 0;
        }
    if (lf) plat_file_close(lf);
    free(zb);
    plat_mutex_unlock(&lock);
    rt_fatal("aoc: file handle table full (%d)", AOC_SLOTS);
    return FS_R_INVALID;
}

static int source_locked(uint64_t h, Row *r, PlatFile **lf, const uint8_t **zb, uint64_t *fsz) {
    if (!aoc_handle(h)) return 0;
    uint64_t j = h - AOC_HANDLE_BASE;
    uint64_t i = handles[j];
    if (!i || !idx) return 0;
    *r = row(i - 1);
    if (lf) *lf = handle_file[j];
    if (zb) *zb = handle_zbuf[j];
    if (fsz) *fsz = handle_size[j];
    return 1;
}

uint32_t aoc_read(uint64_t *out, uint64_t h, int64_t offset, void *buffer, uint64_t size) {
    Row r;
    PlatFile *lf = NULL;
    const uint8_t *zb = NULL;
    uint64_t fsz = 0;
    if (!out || offset < 0) return FS_R_INVALID;
    plat_mutex_lock_shared(&lock);
    if (!source_locked(h, &r, &lf, &zb, &fsz) || (uint64_t)offset > fsz || (!buffer && size)) {
        plat_mutex_unlock_shared(&lock);
        return FS_R_INVALID;
    }
    uint64_t n = size < fsz - (uint64_t)offset ? size : fsz - (uint64_t)offset;
    if (zb) {
        if (n) {
            mem_thaw((uintptr_t)buffer, (size_t)n);
            memcpy(buffer, zb + (uint64_t)offset, (size_t)n);
        }
        plat_mutex_unlock_shared(&lock);
        *out = n;
        return 0;
    }
    PlatFile *src = lf ? lf : image;
    uint64_t base = lf ? 0 : r.offset;
    uint64_t done = 0;
    while (done < n) {
        uint32_t chunk = n - done > (1u << 20) ? (1u << 20) : (uint32_t)(n - done);
        mem_thaw((uintptr_t)buffer + done, chunk);
        int64_t got = plat_file_pread(src, (uint8_t *)buffer + done, chunk, base + (uint64_t)offset + done);
        if (got <= 0) rt_fatal("aoc: read failure at %#llx", (unsigned long long)(base + offset + done));
        done += (uint64_t)got;
    }
    plat_mutex_unlock_shared(&lock);
    *out = done;
    return 0;
}

uint32_t aoc_size(int64_t *out, uint64_t h) {
    Row r;
    uint64_t fsz = 0;
    if (!out) return FS_R_INVALID;
    plat_mutex_lock_shared(&lock);
    int ok = source_locked(h, &r, NULL, NULL, &fsz);
    plat_mutex_unlock_shared(&lock);
    if (!ok) return FS_R_INVALID;
    *out = (int64_t)fsz;
    return 0;
}

void aoc_close(uint64_t h) {
    if (!aoc_handle(h)) rt_fatal("aoc: close of invalid file handle %#llx", (unsigned long long)h);
    uint64_t j = h - AOC_HANDLE_BASE;
    plat_mutex_lock(&lock);
    PlatFile *lf = handle_file[j];
    uint8_t *zb = handle_zbuf[j];
    handles[j] = 0;
    handle_file[j] = NULL;
    handle_zbuf[j] = NULL;
    handle_size[j] = 0;
    plat_mutex_unlock(&lock);
    if (lf) plat_file_close(lf);
    free(zb);
}

uint32_t aoc_entry_type(int *out, const char *path) {
    if (!out) return FS_R_INVALID;
    plat_mutex_lock_shared(&lock);
    uint32_t r = FS_R_INVALID;
    if (owns_locked(path)) {
        char norm[4096];
        char dir[4200];
        int matches = 0;
        if (!romfs_dir_norm(mount_name, path, norm, sizeof norm)) {
            r = FS_R_PATH_NOT_FOUND;
        } else if (!norm[0]) {
            *out = FS_ENTRY_DIRECTORY;
            r = 0;
        } else if (find(norm) != UINT64_MAX) {
            *out = FS_ENTRY_FILE;
            r = 0;
        } else if (snprintf(dir, sizeof dir, "%s/", norm) < (int)sizeof dir &&
                   (lower_bound(dir, strlen(dir), &matches), matches)) {
            *out = FS_ENTRY_DIRECTORY;
            r = 0;
        } else {
            r = FS_R_PATH_NOT_FOUND;
        }
    }
    plat_mutex_unlock_shared(&lock);
    return r;
}

int aoc_list_dir(const char *path, int (*cb)(const char *name, int kind, uint64_t size, void *ctx), void *ctx) {
    plat_mutex_lock_shared(&lock);
    if (!owns_locked(path)) {
        plat_mutex_unlock_shared(&lock);
        return PLAT_FS_NOT_FOUND;
    }
    char rel_clean[4096];
    if (!romfs_dir_norm(mount_name, path, rel_clean, sizeof rel_clean)) {
        plat_mutex_unlock_shared(&lock);
        return PLAT_FS_NOT_FOUND;
    }
    char prefix[4200];
    size_t plen = 0;
    uint64_t i = 0;
    if (rel_clean[0]) {
        int n = snprintf(prefix, sizeof prefix, "%s/", rel_clean);
        if (n < 0 || n >= (int)sizeof prefix) {
            plat_mutex_unlock_shared(&lock);
            return PLAT_FS_NOT_FOUND;
        }
        plen = (size_t)n;
        int matches = 0;
        i = lower_bound(prefix, plen, &matches);
        if (!matches) {
            plat_mutex_unlock_shared(&lock);
            return PLAT_FS_NOT_FOUND;
        }
    } else {
        prefix[0] = 0;
    }
    char last_dir[769] = "";
    size_t last_dlen = 0;
    for (; i < rows; i++) {
        Row r = row(i);
        const char *name = row_name(r);
        if (plen && strncmp(name, prefix, plen)) break;
        const char *rest = name + plen;
        const char *slash = strchr(rest, '/');
        if (slash) {
            size_t dlen = (size_t)(slash - rest);
            if (dlen > 0 && dlen < sizeof last_dir &&
                (dlen != last_dlen || memcmp(rest, last_dir, dlen))) {
                memcpy(last_dir, rest, dlen);
                last_dir[dlen] = 0;
                last_dlen = dlen;
                if (!cb(last_dir, PLAT_FS_DIR, 0, ctx)) break;
            }
        } else {
            if (!cb(rest, PLAT_FS_FILE, r.size, ctx)) break;
        }
    }
    plat_mutex_unlock_shared(&lock);
    return PLAT_FS_OK;
}
