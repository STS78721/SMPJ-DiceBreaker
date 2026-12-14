// Code patch sets (recomp/patches.py, gen.py --patches). The generator lifts both the original and the replacement
// instructions of every patched site, and rt_patch_on[set] picks one when the site runs, so a set is switched at start
// without touching code, and also while the game runs (rt_patch_switch: the frame-limit setting of the menu). The sets,
// their environment switches and defaults, and the patch page come from the generated patches.h; without it (C
// generated without --patches) there are no sets and every site runs the original.
//
// The patch page is the first 4 KiB page after main's image, inside the module window memory.c reserved: replacement
// code reaches it with one adrp, as MacNativeGames' data page after main (games/totk/runtime/game_patches.c). Its
// layout belongs to the sets that use it (frame_rate.c: +0 the 30 Hz ratio, +4 the frame step in seconds, +8 the
// step in 60 Hz ticks).
// Probe modes never call rt_patches_init: every set stays off.
#include "cfg.h"
#include "platform/platform.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"

#if __has_include("patches.h")
#include "patches.h"
#endif
#ifndef RT_PATCH_COUNT
#define RT_PATCH_COUNT 0
#endif

uint8_t rt_patch_on[RT_PATCH_COUNT > 0 ? RT_PATCH_COUNT : 1];   // read by the generated C at every patched site

#if RT_PATCH_COUNT
static const struct { const char *name, *env; int on; } sets[] = {
#define X(i, n, e, d) {#n, e, d},
    RT_PATCH_SETS(X)
#undef X
};
static void *page;
#endif

void rt_patches_init(void) {
#if RT_PATCH_COUNT
    if (!plat_mem_commit(RT_PATCH_PAGE, 0x1000))
        rt_fatal("patches: cannot commit the patch page at %#llx", RT_PATCH_PAGE);
    page = (void *)(uintptr_t)RT_PATCH_PAGE;
    char list[512];
    size_t n = 0;
    list[0] = 0;
    for (int i = 0; i < RT_PATCH_COUNT; i++) {
        const char *e = cfg_get(sets[i].env);
        // a set with a row in the settings table takes its default from there; the generated default serves the rest
        rt_patch_on[i] = (uint8_t)(cfg_meta(sets[i].env) ? cfg_bool(sets[i].env) : e && *e ? strcmp(e, "0") != 0 : sets[i].on);
        n += (size_t)snprintf(list + n, sizeof list - n, "%s%s %s", i ? ", " : "", sets[i].name,
                              rt_patch_on[i] ? "on" : "off");
        if (n >= sizeof list) n = sizeof list - 1;
    }
    rt_log("patches: %s (page %#llx)", list, RT_PATCH_PAGE);
#endif
}

int rt_patch_set(const char *name) {
#if RT_PATCH_COUNT
    for (int i = 0; i < RT_PATCH_COUNT; i++)
        if (!strcmp(sets[i].name, name)) return i;
#endif
    (void)name;
    return -1;
}

int rt_patch_enabled(int set) { return set >= 0 && set < RT_PATCH_COUNT && rt_patch_on[set]; }

void rt_patch_disable(int set) {
    if (set >= 0 && set < RT_PATCH_COUNT) rt_patch_on[set] = 0;
}

void rt_patch_switch(int set, int on) {
    if (set >= 0 && set < RT_PATCH_COUNT) __atomic_store_n(&rt_patch_on[set], (uint8_t)(on != 0), __ATOMIC_RELAXED);
}

void *rt_patch_page(void) {
#if RT_PATCH_COUNT
    return page;
#else
    return NULL;
#endif
}

// ---- guards (`guard` entries in patches-*.txt): fast per-site pointer/vtable validation
// before game code dereferences a register. Failed checks jump to the guard's target.
static int guard_ok(uint64_t p) { return p >= 0x10000 && p < RT_ADDRESS_LIMIT && !(p & 7); }

static uint64_t g_guard_fails;
static int guard_fail(const char *kind, uint64_t v, uint64_t w) {
    uint64_t n = __atomic_add_fetch(&g_guard_fails, 1, __ATOMIC_RELAXED);
    if (n <= 32 || !(n & (n - 1)))
        rt_log("patches: guard %s failed (%llu so far): %#llx %#llx", kind, (unsigned long long)n, (unsigned long long)v,
               (unsigned long long)w);
    return 0;
}

#define GUARD_PAGES 16
static _Thread_local uint64_t g_good[GUARD_PAGES];
static _Thread_local unsigned g_good_next;
static int guard_readable(uint64_t p, uint64_t n) {
    uint64_t first = p >> 12, last = (p + n - 1) >> 12;
    for (uint64_t pg = first; pg <= last; pg++) {
        int hit = 0;
        for (int i = 0; i < GUARD_PAGES && !hit; i++) hit = g_good[i] == pg + 1;
        if (hit) continue;
        if (!plat_mem_readable(pg << 12, 1)) return 0;
        g_good[g_good_next++ % GUARD_PAGES] = pg + 1;
    }
    return 1;
}

int rt_guard_ptr(uint64_t p) {
    if (!guard_ok(p)) return guard_fail("ptr", p, 0);
    return guard_readable(p, 0x50) ? 1 : guard_fail("ptr unmapped", p, 0);
}

int rt_guard_vcall(uint64_t obj) {
    if (!guard_ok(obj)) return guard_fail("vcall object", obj, 0);
    if (!guard_readable(obj, 0x50)) return guard_fail("vcall object unmapped", obj, 0);
    const RtLoaded *m = ldr_count() > 0 ? ldr_module(0) : NULL;
    if (!m) return 1;
    uint64_t data = m->base + m->data_off, end = m->base + m->size, text = m->base, text_end = m->base + m->text_end;
    uint64_t vt = *(const volatile uint64_t *)(uintptr_t)obj;
    if (vt < data || vt + 0x18 > end || (vt & 7)) return guard_fail("vcall vtable", obj, vt);
    uint64_t fn = *(const volatile uint64_t *)(uintptr_t)(vt + 0x10);
    return fn >= text && fn < text_end && !(fn & 3) ? 1 : guard_fail("vcall slot", obj, fn);
}
