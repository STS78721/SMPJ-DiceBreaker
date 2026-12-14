// Adapted from MacNativeGames games/totk/runtime/input.c and hid_feedback.c @ b75be8cf (MIT, Copyright (c) 2026
// MacNativeGames contributors).
// nn::hid overrides: one connected controller fed by input_poll (gamepad and keyboard,
// runtime/input_win.c; nothing pressed with TOTK_INPUT=none). Docked (default) it is a full-key controller as player 1 (id 0, style bit 0); with
// TOTK_OPERATION_MODE=handheld it is the handheld controller (id 0x20, style bit 1) and player 1 is not connected,
// which is the controller the game reads in that mode. Mouse and keyboard report no input. The controller has two
// vibration devices (left, right) played on the gamepad's motors (TOTK_RUMBLE=0: none) and a six-axis sensor fed by
// the gamepad's gyro and accelerometer (TOTK_MOTION=0, live: reads at rest). State layouts follow libnx HID.
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "game_profile.h"
#include "host.h"
#include "input.h"
#include "ov.h"
#include "platform/platform.h"

typedef struct { int64_t sampling; uint64_t buttons; int32_t lx, ly, rx, ry; uint32_t attributes, pad; } NpadState;
typedef struct { int64_t sampling; int32_t x, y, dx, dy, wx, wy; uint32_t buttons, attributes; } MouseState;
typedef struct { int64_t sampling; uint32_t modifiers, attributes; uint64_t keys[4]; } KeyboardState;
typedef struct { int8_t players; uint8_t pad[3]; uint32_t selected; } ControllerSupportResult;
_Static_assert(sizeof(NpadState) == 40 && sizeof(MouseState) == 40 && sizeof(KeyboardState) == 48, "hid state ABI");
_Static_assert(sizeof(ControllerSupportResult) == 8, "controller support result ABI");

enum {
    STYLE_FULL_KEY = 1u << 0,
    STYLE_HANDHELD = 1u << 1,
    STYLE_JOY_DUAL = 1u << 2,
    STYLE_JOY_LEFT = 1u << 3,
    STYLE_JOY_RIGHT = 1u << 4,
    ATTR_CONNECTED = 1u << 0,
    ATTR_LEFT_CONNECTED = 1u << 2,
    ATTR_RIGHT_CONNECTED = 1u << 4,
};

static PlatMutex lock = PLAT_MUTEX_INIT;
static uint32_t styles = STYLE_FULL_KEY;
static uint32_t supported_mask = 0x1ffu;      // bits 0..7 = No1..No8, bit 8 = Handheld (0x20)
static uint32_t disconnected_mask;
static uint8_t joy_single_pref[INPUT_MAX_PLAYERS];  // 0 = dual/full, 1 = single right, 2 = single left
static uint64_t style_events[9];              // bound SystemEventType* for No1..No8 (0..7) and Handheld (8)
static uint32_t last_hotplug_gen;
static int enabled, mouse_ready, keyboard_ready;
static int64_t sample;

static int npad_event_idx(uint32_t id) {
    if (id < 8u) return (int)id;
    if (id == 0x20u) return 8;
    return -1;
}

static uint32_t npad_id_bit(uint32_t id) {
    if (id < 8u) return 1u << id;
    if (id == 0x20u) return 1u << 8;
    return 0u;
}

static void signal_style_events_unlocked(const uint64_t evs[9]) {
    for (int i = 0; i < 9; i++) {
        if (evs[i]) kern_signal_system_event(evs[i]);
    }
}

static void maybe_notify_hotplug(void) {
    uint32_t gen = input_pad_hotplug_gen();
    if (gen == __atomic_load_n(&last_hotplug_gen, __ATOMIC_RELAXED)) return;
    uint64_t evs[9];
    int fire = 0;
    plat_mutex_lock(&lock);
    if (gen != last_hotplug_gen) {
        last_hotplug_gen = gen;
        memcpy(evs, style_events, sizeof evs);
        fire = 1;
    }
    plat_mutex_unlock(&lock);
    if (fire) signal_style_events_unlocked(evs);
}

// Use NpadId::Handheld (0x20) in handheld mode only when the game actually allows 0x20 + STYLE_HANDHELD
// and does not require Player 1 (UE5 titles such as YATMB keep Player 1 bound to NpadId::No1 / FullKey).
static int use_handheld_npad_locked(void) {
    if (!ov_handheld()) return 0;
    if (game_profile_has(GAME_QUIRK_UE5_CVAR_RES) && (supported_mask & 1u) && (styles & STYLE_FULL_KEY))
        return 0;
    if ((supported_mask & (1u << 8)) && (styles & STYLE_HANDHELD)) return 1;
    return 0;
}

static uint32_t pad_id_locked(void) { return use_handheld_npad_locked() ? 0x20u : 0u; }

static uint32_t pad_id(void) {
    plat_mutex_lock_shared(&lock);
    uint32_t v = pad_id_locked();
    plat_mutex_unlock_shared(&lock);
    return v;
}

// Negotiate an active NpadStyleSet bit for a connected slot from the game's allowed `styles` mask.
// Prevents controller lockups when titles (e.g. SMPJ Joy-Con/motion minigames) exclude STYLE_FULL_KEY
// (passing 0x06 Handheld|JoyDual, 0x1e Handheld|JoyDual|JoyLeft|JoyRight, or 0x18 JoyLeft|JoyRight).
static uint32_t pick_style_for_slot_locked(uint32_t id, int slot) {
    if (id == 0x20u) return (styles & STYLE_HANDHELD) ? STYLE_HANDHELD : 0u;
    if (slot >= 0 && slot < INPUT_MAX_PLAYERS && joy_single_pref[slot] && !(styles & STYLE_FULL_KEY)) {
        if (joy_single_pref[slot] == 2 && (styles & STYLE_JOY_LEFT)) return STYLE_JOY_LEFT;
        if (styles & STYLE_JOY_RIGHT) return STYLE_JOY_RIGHT;
        if (styles & STYLE_JOY_LEFT) return STYLE_JOY_LEFT;
    }
    if (styles & STYLE_FULL_KEY) return STYLE_FULL_KEY;
    if (styles & STYLE_JOY_DUAL) return STYLE_JOY_DUAL;
    if (styles & STYLE_JOY_RIGHT) return STYLE_JOY_RIGHT;
    if (styles & STYLE_JOY_LEFT) return STYLE_JOY_LEFT;
    return 0u;
}

// Resolve a Switch NpadIdType to host player slot (0..INPUT_MAX_PLAYERS-1), or -1 if not present on host.
// P1 (No1 or Handheld) is always present (gamepad 0 + keyboard/mouse); P2..P4 (No2..No4) are present whenever
// a corresponding SDL gamepad is connected. Call WITHOUT holding `lock` (calls input_pad_connected).
static int npad_host_slot(uint32_t id, int use_hh) {
    if (use_hh) {
        if (id == 0x20u) return 0;
        if (id >= 1u && id < (uint32_t)INPUT_MAX_PLAYERS && input_pad_connected((int)id)) return (int)id;
        return -1;
    }
    if (id == 0u) return 0;
    if (id >= 1u && id < (uint32_t)INPUT_MAX_PLAYERS && input_pad_connected((int)id)) return (int)id;
    return -1;
}

static int npad_resolve_active(uint32_t id, uint32_t *out_style) {
    maybe_notify_hotplug();
    plat_mutex_lock_shared(&lock);
    int use_hh = use_handheld_npad_locked();
    plat_mutex_unlock_shared(&lock);
    int slot = npad_host_slot(id, use_hh);
    if (slot < 0) {
        if (out_style) *out_style = 0;
        return -1;
    }
    uint32_t bit = npad_id_bit(id);
    plat_mutex_lock_shared(&lock);
    uint32_t st = (enabled && (supported_mask & bit) && !(disconnected_mask & bit))
                      ? pick_style_for_slot_locked(id, slot) : 0u;
    plat_mutex_unlock_shared(&lock);
    if (out_style) *out_style = st;
    return st ? slot : -1;
}

static const uint32_t *need_id(Cpu *c, int i, const char *fn) {
    const uint32_t *id = arg_p(c, i);
    if (!id) rt_fatal("nn::hid::%s: null controller id", fn);
    return id;
}

// void InitializeNpad()
static void ov_initialize_npad(Cpu *c) {
    (void)c;
    int n = input_pad_count();
    plat_mutex_lock(&lock);
    enabled = 1;
    last_hotplug_gen = input_pad_hotplug_gen();
    plat_mutex_unlock(&lock);
    rt_log("hid: controllers initialized (%d gamepad(s) connected, %s mode, up to %d players, dynamic Joy-Con style negotiation)",
           n, pad_id() == 0x20u ? "handheld" : "full-key", INPUT_MAX_PLAYERS);
}

// void SetSupportedNpadIdType(const NpadIdType *ids, size_t count)
static void ov_supported_ids(Cpu *c) {
    const uint32_t *ids = arg_p(c, 0);
    uint64_t n = arg_x(c, 1);
    if (n > 10 || (!ids && n)) rt_fatal("nn::hid::SetSupportedNpadIdType: invalid id list (%llu ids)", (unsigned long long)n);
    uint32_t mask = 0;
    for (uint64_t i = 0; i < n; i++) mask |= npad_id_bit(ids[i]);
    uint64_t evs[9];
    int changed = 0;
    plat_mutex_lock(&lock);
    if (supported_mask != mask || (disconnected_mask & mask)) changed = 1;
    supported_mask = mask;
    disconnected_mask &= ~mask;
    memcpy(evs, style_events, sizeof evs);
    plat_mutex_unlock(&lock);
    if (changed) signal_style_events_unlocked(evs);
}

// void SetSupportedNpadStyleSet(NpadStyleSet styles)
static void ov_supported_styles(Cpu *c) {
    uint32_t ns = (uint32_t)arg_x(c, 0);
    uint64_t evs[9];
    uint32_t p1_st = 0;
    int changed = 0;
    plat_mutex_lock(&lock);
    if (styles != ns) {
        styles = ns;
        changed = 1;
        // Re-enable controllers when a minigame switches style masks (e.g. FullKey -> JoyDual/JoyRight).
        disconnected_mask = 0;
    }
    p1_st = pick_style_for_slot_locked(pad_id_locked(), 0);
    memcpy(evs, style_events, sizeof evs);
    plat_mutex_unlock(&lock);
    if (changed) {
        rt_log("hid: SetSupportedNpadStyleSet(%#x) -> P1 active style %#x", ns, p1_st);
        signal_style_events_unlocked(evs);
    }
}

// NpadStyleSet GetNpadStyleSet(const NpadIdType &id)
static void ov_style_set(Cpu *c) {
    uint32_t id = *need_id(c, 0, "GetNpadStyleSet");
    uint32_t v = 0;
    npad_resolve_active(id, &v);
    ret_x(c, v);
}

static void fill_npad_state_for_style(NpadState *s, int slot, uint32_t want) {
    uint64_t b = 0;
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
    input_poll_player(slot, &b, &lx, &ly, &rx, &ry);
    if (want == STYLE_JOY_DUAL) {
        s->attributes = ATTR_CONNECTED | ATTR_LEFT_CONNECTED | ATTR_RIGHT_CONNECTED;
    } else if (want == STYLE_JOY_LEFT) {
        s->attributes = ATTR_CONNECTED | ATTR_LEFT_CONNECTED;
        // Map bumpers/triggers onto Joy-Con Left SL (bit 24) / SR (bit 25) so single-Joy-Con minigames work on PC pads.
        if (b & ((1ull << 6) | (1ull << 8))) b |= (1ull << 24);
        if (b & ((1ull << 7) | (1ull << 9))) b |= (1ull << 25);
    } else if (want == STYLE_JOY_RIGHT) {
        s->attributes = ATTR_CONNECTED | ATTR_RIGHT_CONNECTED;
        // Mirror left stick onto right stick when right stick is idle so standard PC controllers steer single-Joy-Con games.
        if (rx == 0 && ry == 0) {
            rx = lx;
            ry = ly;
            b |= ((b >> 16) & 0xfull) << 20;
        }
        // Map bumpers/triggers onto Joy-Con Right SL (bit 26) / SR (bit 27).
        if (b & ((1ull << 6) | (1ull << 8))) b |= (1ull << 26);
        if (b & ((1ull << 7) | (1ull << 9))) b |= (1ull << 27);
    } else {
        s->attributes = ATTR_CONNECTED;
    }
    s->buttons = b;
    s->lx = lx;
    s->ly = ly;
    s->rx = rx;
    s->ry = ry;
}

// int GetNpadStates(<State> *out, int count, const NpadIdType &id): the newest state only.
static void npad_states(Cpu *c, uint32_t want) {
    NpadState *out = arg_p(c, 0);
    int max = (int)arg_x(c, 1);
    uint32_t id = *need_id(c, 2, "GetNpadStates");
    if (max <= 0) { ret_x(c, 0); return; }
    if (!out) rt_fatal("nn::hid::GetNpadStates: null output");
    uint32_t active = 0;
    int slot = want ? npad_resolve_active(id, &active) : -1;
    plat_mutex_lock(&lock);
    NpadState s = {.sampling = ++sample};
    plat_mutex_unlock(&lock);
    if (slot >= 0 && active == want) fill_npad_state_for_style(&s, slot, want);
    *out = s;
    ret_x(c, 1);
}
static void ov_states_full_key(Cpu *c) { npad_states(c, STYLE_FULL_KEY); }
static void ov_states_handheld(Cpu *c) { npad_states(c, STYLE_HANDHELD); }
static void ov_states_joy_dual(Cpu *c) { npad_states(c, STYLE_JOY_DUAL); }
static void ov_states_joy_left(Cpu *c) { npad_states(c, STYLE_JOY_LEFT); }
static void ov_states_joy_right(Cpu *c) { npad_states(c, STYLE_JOY_RIGHT); }

typedef struct { uint32_t main, sub; } NpadControllerColor;

static void npad_state(Cpu *c, uint32_t want) {
    NpadState *out = arg_p(c, 0);
    uint32_t id = *need_id(c, 1, "GetNpadState");
    if (!out) rt_fatal("nn::hid::GetNpadState: null output");
    uint32_t active = 0;
    int slot = want ? npad_resolve_active(id, &active) : -1;
    plat_mutex_lock(&lock);
    NpadState s = {.sampling = ++sample};
    plat_mutex_unlock(&lock);
    if (slot >= 0 && active == want) fill_npad_state_for_style(&s, slot, want);
    *out = s;
}
static void ov_state_full_key(Cpu *c) { npad_state(c, STYLE_FULL_KEY); }
static void ov_state_handheld(Cpu *c) { npad_state(c, STYLE_HANDHELD); }
static void ov_state_joy_dual(Cpu *c) { npad_state(c, STYLE_JOY_DUAL); }
static void ov_state_joy_left(Cpu *c) { npad_state(c, STYLE_JOY_LEFT); }
static void ov_state_joy_right(Cpu *c) { npad_state(c, STYLE_JOY_RIGHT); }

static void ov_get_supported_styles(Cpu *c) {
    plat_mutex_lock_shared(&lock);
    uint32_t s = styles;
    plat_mutex_unlock_shared(&lock);
    ret_x(c, s);
}

static void ov_controller_color(Cpu *c) {
    NpadControllerColor *col = arg_p(c, 0);
    if (col) {
        col->main = 0x828282;
        col->sub = 0x0a0a0a;
    }
    ret_x(c, 0);
}

static void ov_controller_color_dual(Cpu *c) {
    NpadControllerColor *l = arg_p(c, 0);
    NpadControllerColor *r = arg_p(c, 1);
    if (l) { l->main = 0x0ab9e6; l->sub = 0x001e32; }
    if (r) { r->main = 0xff3c28; r->sub = 0x1e000a; }
    ret_x(c, 0);
}

static void ov_controller_support_arg_default(Cpu *c) {
    uint8_t *p = arg_p(c, 0);
    if (p) {
        memset(p, 0, 0x20);
        p[1] = INPUT_MAX_PLAYERS;   // playerCountMax
        p[2] = 1;                   // enableTakeOverConnection
        p[3] = 1;                   // enableLeftJustify
        p[4] = 1;                   // enablePermitJoyDual
    }
}

// void SetNpadJoyHoldType(NpadJoyHoldType type)
static int hold_type = 0;
static void ov_hold_type(Cpu *c) {
    int64_t t = (int32_t)arg_x(c, 0);
    if (t < 0 || t > 1) rt_fatal("nn::hid::SetNpadJoyHoldType: invalid hold type %lld", (long long)t);
    hold_type = (int)t;
}
static void ov_get_hold_type(Cpu *c) { ret_x(c, (uint32_t)hold_type); }

// void DisconnectNpad(const NpadIdType &id)
static void ov_disconnect(Cpu *c) {
    uint32_t id = *need_id(c, 0, "DisconnectNpad");
    uint32_t bit = npad_id_bit(id);
    if (!bit) return;
    uint64_t evs[9];
    plat_mutex_lock(&lock);
    disconnected_mask |= bit;
    memcpy(evs, style_events, sizeof evs);
    plat_mutex_unlock(&lock);
    signal_style_events_unlocked(evs);
}

// Result ShowControllerSupport(ControllerSupportResultInfo *out, const ControllerSupportArg &arg): report all
// currently connected players (clamped to the game's requested max when non-zero) and clear disconnects.
static void controller_support_common(ControllerSupportResult *out, const int8_t *arg) {
    int n = input_pad_count();
    if (n < 1) n = 1;
    if (n > INPUT_MAX_PLAYERS) n = INPUT_MAX_PLAYERS;
    int min_p = arg ? arg[0] : 0;
    int max_p = arg ? arg[1] : 0;
    if (max_p > 0 && n > max_p) n = max_p;
    uint64_t evs[9];
    plat_mutex_lock(&lock);
    disconnected_mask = 0;
    uint32_t sel = pad_id_locked();
    memcpy(evs, style_events, sizeof evs);
    plat_mutex_unlock(&lock);
    signal_style_events_unlocked(evs);
    if (out) *out = (ControllerSupportResult){.players = (int8_t)n, .selected = sel};
    rt_log("hid: ShowControllerSupport(min=%d, max=%d) -> %d player(s) (selected id %#x)", min_p, max_p, n, sel);
}

static void ov_controller_support(Cpu *c) {
    controller_support_common(arg_p(c, 0), arg_p(c, 1));
    ret_x(c, 0);
}

static void ov_controller_support_no_out(Cpu *c) {
    controller_support_common(NULL, arg_p(c, 0));
    ret_x(c, 0);
}

static void ov_initialize_mouse(Cpu *c) {
    (void)c;
    plat_mutex_lock(&lock);
    mouse_ready = 1;
    plat_mutex_unlock(&lock);
}

static void ov_initialize_keyboard(Cpu *c) {
    (void)c;
    plat_mutex_lock(&lock);
    keyboard_ready = 1;
    plat_mutex_unlock(&lock);
}

// int GetMouseStates(MouseState *out, int count): a mouse that is not connected
static void ov_mouse_states(Cpu *c) {
    MouseState *out = arg_p(c, 0);
    int max = (int)arg_x(c, 1);
    if (max <= 0) { ret_x(c, 0); return; }
    if (!out) rt_fatal("nn::hid::GetMouseStates: null output");
    plat_mutex_lock(&lock);
    if (!mouse_ready) rt_fatal("nn::hid::GetMouseStates before InitializeMouse");
    *out = (MouseState){.sampling = ++sample};
    plat_mutex_unlock(&lock);
    ret_x(c, 1);
}

// void GetMouseState(MouseState *out): a mouse that is not connected
static void ov_mouse_state(Cpu *c) {
    MouseState *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::GetMouseState: null output");
    plat_mutex_lock(&lock);
    if (!mouse_ready) rt_fatal("nn::hid::GetMouseState before InitializeMouse");
    *out = (MouseState){.sampling = ++sample};
    plat_mutex_unlock(&lock);
}

// void GetKeyboardState(KeyboardState *out): a keyboard with no key down
static void ov_keyboard_state(Cpu *c) {
    KeyboardState *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::GetKeyboardState: null output");
    plat_mutex_lock(&lock);
    if (!keyboard_ready) rt_fatal("nn::hid::GetKeyboardState before InitializeKeyboard");
    *out = (KeyboardState){.sampling = ++sample};
    plat_mutex_unlock(&lock);
}

// int GetKeyboardStates(KeyboardState *out, int count): a keyboard with no key down
static void ov_keyboard_states(Cpu *c) {
    KeyboardState *out = arg_p(c, 0);
    int max = (int)arg_x(c, 1);
    if (max <= 0) { ret_x(c, 0); return; }
    if (!out) rt_fatal("nn::hid::GetKeyboardStates: null output");
    plat_mutex_lock(&lock);
    if (!keyboard_ready) rt_fatal("nn::hid::GetKeyboardStates before InitializeKeyboard");
    *out = (KeyboardState){.sampling = ++sample};
    plat_mutex_unlock(&lock);
    ret_x(c, 1);
}

// ---- vibration and six-axis sensor (MacNativeGames hid_feedback.c)
// Handles are the SDK's (nn::hid::utility, sdk+0x4a6e00 and sdk+0x4a6ab0): byte 0 the style index (3 full-key,
// 4 handheld), byte 1 the controller id, byte 2 the device (vibration 0 left / 1 right, six-axis 2). Every call under
// the public functions goes through nn::hid::detail (sdk's PLT), answered here instead of by the hid service, including
// the batches VibrationTarget queues through detail::EnqueueVibrationValue into detail::SendVibrationValues.
// VibrationValue {amplitude low, frequency low, amplitude high, frequency high}: 0..1 and Hz, neutral 0/160/0/320.
typedef struct { float amp_low, freq_low, amp_high, freq_high; } VibrationValue;
typedef struct { uint32_t type, position; } VibrationDeviceInfo;   // type 1 linear resonant actuator; position 1 left, 2 right
_Static_assert(sizeof(VibrationValue) == 16 && sizeof(VibrationDeviceInfo) == 8, "vibration ABI");

enum {
    STYLE_INDEX_FULL_KEY = 3,
    STYLE_INDEX_HANDHELD = 4,
    STYLE_INDEX_JOY_DUAL = 5,
    STYLE_INDEX_JOY_LEFT = 6,
    STYLE_INDEX_JOY_RIGHT = 7,
    SIX_AXIS_DEVICE = 2,
    RUMBLE_MS = 250
};
#define RUMBLE_STALE_NS 250000000ull     // a side the game has not updated for 250 ms is silent
#define RUMBLE_REFRESH_NS 50000000ull    // an unchanged value is sent again every 50 ms (its 250 ms start over)
#define RUMBLE_MIN_GAP_NS 10000000ull    // a changed value at most every 10 ms (the game streams every few ms)
static const VibrationValue vib_neutral = {0, 160, 0, 320};

static int env_zero(const char *name) {
    const char *e = cfg_get(name);
    return e && !strcmp(e, "0");
}

static void once(volatile int32_t *flag, const char *fmt, uint32_t v) {
    if (!plat_xchg32(flag, 1)) rt_log(fmt, v);
}

// TOTK_RUMBLE_STRENGTH (percent, 0..300, default 130; 0 = off) and TOTK_RUMBLE_CURVE (exponent on the amplitude, 0.2..1.5,
// default 0.6). HD rumble is strong at low amplitude, an ERM motor hardly turns there, so weak values are lifted by the
// curve (0.1 -> 0.25) and the strength scales the result (saturating at 65535; 0.66 and up reach full drive at 130 %).
// Both are live settings (the menu): read again whenever cfg_version changes.
static float rumble_strength = 1.3f, rumble_curve = 0.6f;
static volatile int32_t rumble_cfg_logged;
static unsigned rumble_cfg_seen = ~0u;
static float cfg_float(const char *name, float lo, float hi) {
    double v = cfg_double(name);
    return (float)(v < lo ? lo : v > hi ? hi : v);
}
static void rumble_cfg(void) {
    unsigned v = cfg_version();
    if (v == rumble_cfg_seen) return;
    rumble_cfg_seen = v;
    rumble_strength = cfg_float("TOTK_RUMBLE_STRENGTH", 0, 300) / 100;
    rumble_curve = cfg_float("TOTK_RUMBLE_CURVE", 0.2f, 1.5f);
    int trig = input_rumble_triggers_enabled();
    if (!plat_xchg32(&rumble_cfg_logged, 1))
        rt_log("hid: rumble strength %.0f%%, curve %.2f, triggers %s", rumble_strength * 100, rumble_curve, trig ? "on" : "off");
}
static uint16_t motor(float a) { return rumble_motor(a, rumble_curve, rumble_strength); }

static uint32_t style_to_index(uint32_t st) {
    if (st == STYLE_HANDHELD) return STYLE_INDEX_HANDHELD;
    if (st == STYLE_JOY_DUAL) return STYLE_INDEX_JOY_DUAL;
    if (st == STYLE_JOY_LEFT) return STYLE_INDEX_JOY_LEFT;
    if (st == STYLE_JOY_RIGHT) return STYLE_INDEX_JOY_RIGHT;
    return STYLE_INDEX_FULL_KEY;
}

// The SDK's id check (utility functions): players 1-8, other (0x10) and handheld (0x20); the public functions abort
// on another id.
static uint32_t handle_id(Cpu *c, const char *fn) {
    uint32_t id = *need_id(c, 2, fn);
    if (id >= 8 && id != 0x10 && id != 0x20) rt_fatal("nn::hid::%s: invalid controller id %#x", fn, id);
    return id;
}

// int GetVibrationDeviceHandles(VibrationDeviceHandle *out, int count, const NpadIdType &id, NpadStyleSet style):
// utility::GetVibrationDeviceHandles' table, the first style bit in its order; none with TOTK_RUMBLE=0.
static void ov_vibration_handles(Cpu *c) {
    uint32_t *out = arg_p(c, 0), style = (uint32_t)arg_x(c, 3);
    int max = (int)arg_x(c, 1);
    uint32_t id = handle_id(c, "GetVibrationDeviceHandles");
    if (!out || max <= 0 || __builtin_popcount(style) != 1)
        rt_fatal("nn::hid::GetVibrationDeviceHandles: invalid arguments (count %d, styles %#x)", max, style);
    static volatile int32_t asked;
    rumble_cfg();
    // strength 0 keeps the devices (silent), so the menu can turn rumble up again
    if (env_zero("TOTK_RUMBLE")) { once(&asked, "hid: no vibration devices (TOTK_RUMBLE=%u)", 0); ret_x(c, 0); return; }
    static const struct { uint8_t bit, n; uint32_t base; } t[] = {
        {0, 2, 0x3}, {1, 2, 0x4}, {2, 2, 0x5}, {3, 1, 0x6}, {4, 1, 0x10007}, {5, 1, 0x8}, {10, 1, 0xd}, {8, 2, 0x4},
        {30, 2, 0x21}, {29, 2, 0x20}};
    int n = 0;
    for (size_t i = 0; i < sizeof t / sizeof *t && !n; i++) {
        if (!(style >> t[i].bit & 1)) continue;
        n = t[i].n < max ? t[i].n : max;
        for (int k = 0; k < n; k++) out[k] = (t[i].base | id << 8) + ((uint32_t)k << 16);
    }
    once(&asked, "hid: the game asked for its vibration devices (first handle %#x)", n ? out[0] : 0);
    ret_x(c, (uint64_t)n);
}

// int GetSixAxisSensorHandles(SixAxisSensorHandle *out, int count, const NpadIdType &id, NpadStyleSet style):
// utility::GetSixAxisSensorHandle's order (one sensor per style, two for the Joy-Con pair). Also with TOTK_MOTION=0: the
// sensor then reads at rest (six_fill), so the menu can turn motion on while the game runs.
static void ov_six_axis_handles(Cpu *c) {
    uint32_t *out = arg_p(c, 0), style = (uint32_t)arg_x(c, 3);
    int max = (int)arg_x(c, 1);
    uint32_t id = handle_id(c, "GetSixAxisSensorHandles");
    if (!out || max <= 0) rt_fatal("nn::hid::GetSixAxisSensorHandles: invalid arguments (count %d)", max);
    static volatile int32_t asked;
    uint32_t base = 0, n = 1;
    if (style & 1) base = 0x20003;
    else if (style & 2) base = 0x20004;
    else if (style & 4) base = 0x5, n = 2;
    else if (style & 8) base = 0x6;
    else if (style & 0x10) base = 0x10007;
    else if (style & 0x20) base = 0x20003;
    else if (style & 0xe80) n = 0;
    else if (style & 0x100) base = 0x20004;
    else if ((style & 0x60000040) == 0x40) base = 0x20003;
    else n = 0;
    if (n > (uint32_t)max) n = (uint32_t)max;
    for (uint32_t k = 0; k < n; k++) out[k] = (base | id << 8) + (k << 16);
    once(&asked, "hid: the game asked for its six-axis sensor (first handle %#x)", n ? out[0] : 0);
    ret_x(c, n);
}

static const uint32_t *need_handle(const void *p, const char *fn) {
    if (!p) rt_fatal("nn::hid::detail::%s: null handle", fn);
    return p;
}

// Resolve a vibration handle to player slot (0..INPUT_MAX_PLAYERS-1) and side (0 left, 1 right), or -1.
static int vibration_side(const uint32_t *h, const char *fn, int *out_player) {
    uint32_t v = *need_handle(h, fn), sidx = v & 0xff, id = (v >> 8) & 0xff, dev = (v >> 16) & 0xff;
    uint32_t pstyle = 0;
    int slot = npad_resolve_active(id, &pstyle);
    uint32_t expect_idx = style_to_index(pstyle);
    if (slot >= 0 && (sidx == expect_idx || (sidx >= STYLE_INDEX_FULL_KEY && sidx <= STYLE_INDEX_JOY_RIGHT)) && dev < 2) {
        if (out_player) *out_player = slot;
        return (int)dev;
    }
    static volatile int32_t warned;
    once(&warned, "hid: vibration call for handle %#x, not a device of a connected controller: ignored", v);
    if (out_player) *out_player = -1;
    return -1;
}

static PlatMutex vib_lock = PLAT_MUTEX_INIT;
static VibrationValue vib_last[INPUT_MAX_PLAYERS][2];                       // vib_lock
static uint64_t vib_at[INPUT_MAX_PLAYERS][2], sent_at[INPUT_MAX_PLAYERS];   // vib_lock
static uint16_t sent_low[INPUT_MAX_PLAYERS], sent_high[INPUT_MAX_PLAYERS];  // vib_lock
static int vib_allowed = 1;                                                 // vib_lock: PermitVibration

static float clamp01(float v) { return v > 0 ? (v < 1 ? v : 1) : 0; }   // NaN -> 0
// Share of a band at f Hz that goes to the light (high-frequency, right) motor: none at 160 Hz and below (the low band's
// neutral frequency), all at 320 Hz and above (the high band's), log scale between.
static float light_share(float f) { return f > 160 ? (f < 320 ? log2f(f / 160) : 1) : 0; }

// Switch HD rumble -> SDL_RumbleGamepad per player. Each side's two bands split by frequency between the heavy (low) and
// the light (high) motor (light_share) and add up as energy per motor (root of the summed squares); the stronger side
// drives each motor. A side the game has not updated for 250 ms is silent. Under vib_lock.
static void rumble_update_player(int player, uint64_t now) {
    if (player < 0 || player >= INPUT_MAX_PLAYERS) return;
    float heavy = 0, light = 0;
    rumble_cfg();
    for (int s = 0; s < 2 && vib_allowed; s++) {
        if (!vib_at[player][s] || now - vib_at[player][s] > RUMBLE_STALE_NS) continue;
        const VibrationValue *v = &vib_last[player][s];
        float al = clamp01(v->amp_low), ah = clamp01(v->amp_high), sl = light_share(v->freq_low), sh = light_share(v->freq_high);
        float h = sqrtf(al * (1 - sl) * al * (1 - sl) + ah * (1 - sh) * ah * (1 - sh));
        float l = sqrtf(al * sl * al * sl + ah * sh * ah * sh);
        if (h > heavy) heavy = h;
        if (l > light) light = l;
    }
    uint16_t lo = motor(clamp01(heavy)), hi = motor(clamp01(light));
    int changed = lo != sent_low[player] || hi != sent_high[player], on = lo || hi;
    if (changed ? on && now - sent_at[player] < RUMBLE_MIN_GAP_NS : !on || now - sent_at[player] < RUMBLE_REFRESH_NS) return;
    input_rumble_player(player, lo, hi, on ? RUMBLE_MS : 0);
    sent_low[player] = lo, sent_high[player] = hi, sent_at[player] = now;
}

static void play(int player, int side, const VibrationValue *v) {
    if (!v) rt_fatal("nn::hid::detail::SendVibrationValue: null value");
    if (player < 0 || player >= INPUT_MAX_PLAYERS || side < 0) return;
    VibrationValue c = *v;
    if (!isfinite(c.amp_low) || !isfinite(c.amp_high) || !isfinite(c.freq_low) || !isfinite(c.freq_high)) c = vib_neutral;
    static volatile int32_t first, first_on;
    if (!plat_xchg32(&first, 1))
        rt_log("hid: first vibration value from the game: P%d %s %.2f@%.0f Hz %.2f@%.0f Hz", player + 1, side ? "right" : "left",
               (double)c.amp_low, (double)c.freq_low, (double)c.amp_high, (double)c.freq_high);
    if ((c.amp_low > 0.01f || c.amp_high > 0.01f) && !plat_xchg32(&first_on, 1))
        rt_log("hid: first non-zero vibration from the game: P%d %s %.2f@%.0f Hz %.2f@%.0f Hz", player + 1, side ? "right" : "left",
               (double)c.amp_low, (double)c.freq_low, (double)c.amp_high, (double)c.freq_high);
    uint64_t now = kern_now_ns();
    plat_mutex_lock(&vib_lock);
    vib_last[player][side] = c;
    vib_at[player][side] = now;
    rumble_update_player(player, now);
    plat_mutex_unlock(&vib_lock);
}

// Result detail::InitializeVibrationDevice(const VibrationDeviceHandle &)
static void ov_vib_init(Cpu *c) {
    static volatile int32_t logged[INPUT_MAX_PLAYERS];
    const uint32_t *h = arg_p(c, 0);
    int player = -1;
    if (vibration_side(h, "InitializeVibrationDevice", &player) >= 0 && player >= 0)
        once(&logged[player], "hid: the game initialized vibration devices (handle %#x)", *h);
    ret_x(c, 0);
}

// Result detail::SendVibrationValue(const VibrationDeviceHandle &, const VibrationValue &)
static void ov_vib_send(Cpu *c) {
    int player = -1;
    int side = vibration_side(arg_p(c, 0), "SendVibrationValue", &player);
    play(player, side, arg_p(c, 1));
    ret_x(c, 0);
}

// Result detail::SendVibrationValues(const VibrationDeviceHandle *, const VibrationValue *, int count)
static void ov_vib_send_many(Cpu *c) {
    const uint32_t *h = arg_p(c, 0);
    const VibrationValue *v = arg_p(c, 1);
    int n = (int)arg_x(c, 2);
    if (n < 0 || (n && (!h || !v))) rt_fatal("nn::hid::detail::SendVibrationValues: invalid batch (%d values)", n);
    for (int i = 0; i < n; i++) {
        int player = -1;
        int side = vibration_side(&h[i], "SendVibrationValues", &player);
        play(player, side, &v[i]);
    }
    ret_x(c, 0);
}

// Result detail::GetActualVibrationValue(VibrationValue *out, const VibrationDeviceHandle &): the last value sent
static void ov_vib_actual(Cpu *c) {
    VibrationValue *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::detail::GetActualVibrationValue: null output");
    int player = -1;
    int side = vibration_side(arg_p(c, 1), "GetActualVibrationValue", &player);
    VibrationValue v = vib_neutral;
    plat_mutex_lock_shared(&vib_lock);
    if (side >= 0 && player >= 0 && vib_at[player][side]) v = vib_last[player][side];
    plat_mutex_unlock_shared(&vib_lock);
    *out = v;
    ret_x(c, 0);
}

// Result detail::GetVibrationDeviceInfo(VibrationDeviceInfo *out, const VibrationDeviceHandle &)
static void ov_vib_info(Cpu *c) {
    VibrationDeviceInfo *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::detail::GetVibrationDeviceInfo: null output");
    int side = vibration_side(arg_p(c, 1), "GetVibrationDeviceInfo", NULL);
    *out = side >= 0 ? (VibrationDeviceInfo){1, (uint32_t)side + 1} : (VibrationDeviceInfo){0, 0};
    ret_x(c, 0);
}

// Result detail::IsVibrationDeviceMounted(bool *out, const VibrationDeviceHandle &)
static void ov_vib_mounted(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::detail::IsVibrationDeviceMounted: null output");
    *out = vibration_side(arg_p(c, 1), "IsVibrationDeviceMounted", NULL) >= 0;
    ret_x(c, 0);
}

// Result detail::IsVibrationPermitted(bool *out)
static void ov_vib_permitted(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::detail::IsVibrationPermitted: null output");
    plat_mutex_lock_shared(&vib_lock);
    *out = (uint8_t)vib_allowed;
    plat_mutex_unlock_shared(&vib_lock);
    ret_x(c, 0);
}

// Result detail::PermitVibration(bool): off silences all gamepads at once
static void ov_vib_permit(Cpu *c) {
    int on = (arg_x(c, 0) & 0xff) != 0;
    uint64_t now = kern_now_ns();
    plat_mutex_lock(&vib_lock);
    vib_allowed = on;
    for (int p = 0; p < INPUT_MAX_PLAYERS; p++) rumble_update_player(p, now);
    plat_mutex_unlock(&vib_lock);
    ret_x(c, 0);
}

static volatile int32_t six_running[INPUT_MAX_PLAYERS];   // StartSixAxisSensor .. StopSixAxisSensor per player

static int six_axis_slot(const uint32_t *h, const char *fn) {
    uint32_t v = *need_handle(h, fn), sidx = v & 0xff, id = (v >> 8) & 0xff, dev = (v >> 16) & 0xff;
    uint32_t pstyle = 0;
    int slot = npad_resolve_active(id, &pstyle);
    if (slot >= 0) {
        if ((sidx == STYLE_INDEX_FULL_KEY || sidx == STYLE_INDEX_HANDHELD) && dev == SIX_AXIS_DEVICE) return slot;
        if (sidx == STYLE_INDEX_JOY_DUAL && dev < 2) return slot;
        if (sidx == STYLE_INDEX_JOY_LEFT && dev == 0) return slot;
        if (sidx == STYLE_INDEX_JOY_RIGHT && dev < 2) return slot;
    }
    static volatile int32_t warned;
    once(&warned, "hid: six-axis call for handle %#x, not a connected controller's sensor: reads at rest", v);
    return -1;
}

// Result detail::StartSixAxisSensor(const SixAxisSensorHandle &): angle and direction start over
static void ov_six_start(Cpu *c) {
    const uint32_t *h = arg_p(c, 0);
    int slot = six_axis_slot(h, "StartSixAxisSensor");
    if (slot >= 0) {
        static volatile int32_t logged[INPUT_MAX_PLAYERS];
        once(&logged[slot], "hid: the game started the six-axis sensor (handle %#x)", *h);
        motion_restart(motion_player(slot));
        input_motion_start();
        plat_xchg32(&six_running[slot], 1);
    }
    ret_x(c, 0);
}

// Result detail::StopSixAxisSensor(const SixAxisSensorHandle &)
static void ov_six_stop(Cpu *c) {
    int slot = six_axis_slot(arg_p(c, 0), "StopSixAxisSensor");
    if (slot >= 0) plat_xchg32(&six_running[slot], 0);
    ret_x(c, 0);
}

// All max entries, newest first: the game reads all 16 it asks for and ignores the count (main+0x2a268e0). A short
// history repeats its oldest sample. No motion (sensor not started, no gamepad, one without a gyro, TOTK_MOTION=0):
// a controller lying still, not marked connected.
static int six_fill(MotionState *s, int max, const uint32_t *h, const char *fn) {
    if (max <= 0) return 0;
    if (!s) rt_fatal("nn::hid::detail::%s: null output", fn);
    int slot = six_axis_slot(h, fn);
    int live = slot >= 0 && six_running[slot] && input_motion_enabled();
    int n = live ? motion_read(motion_player(slot), s, max, kern_now_ns()) : 0;
    if (!n) {
        static const MotionState rest = {.acc = {0, 0, -1}, .dir = {1, 0, 0, 0, 1, 0, 0, 0, 1}};
        for (int i = 0; i < max; i++) s[i] = rest;
    } else
        for (int i = n; i < max; i++) s[i] = s[n - 1];
    static volatile int32_t first_rest, first_live;
    if (!n && slot >= 0 && six_running[slot]) once(&first_rest, "hid: six-axis read with no motion samples: at rest (%u states)", (uint32_t)max);
    if (n) once(&first_live, "hid: first six-axis read with live motion (%u samples)", (uint32_t)n);
    return max;
}

// Result detail::GetSixAxisSensorStates(int *count, SixAxisSensorState *out, int max, const SixAxisSensorHandle &)
static void ov_six_states(Cpu *c) {
    int32_t *count = arg_p(c, 0);
    if (!count) rt_fatal("nn::hid::detail::GetSixAxisSensorStates: null count");
    *count = six_fill(arg_p(c, 1), (int)arg_x(c, 2), arg_p(c, 3), "GetSixAxisSensorStates");
    ret_x(c, 0);
}

// Result detail::GetSixAxisSensorState(SixAxisSensorState *out, const SixAxisSensorHandle &)
static void ov_six_state(Cpu *c) {
    six_fill(arg_p(c, 0), 1, arg_p(c, 1), "GetSixAxisSensorState");
    ret_x(c, 0);
}

// ---- Switch 2 SDK (Donkey Kong Bananza): public names for what TotK's SDK had under nn::hid::detail, and the
// touch screen and Joy-Con assignment calls TotK never made.

// int GetSixAxisSensorStates(SixAxisSensorState *out, int count, const SixAxisSensorHandle &): the count is returned
static void ov_six_states_public(Cpu *c) {
    ret_x(c, (uint64_t)(int64_t)six_fill(arg_p(c, 0), (int)arg_x(c, 1), arg_p(c, 2), "GetSixAxisSensorStates"));
}

// void InitializeTouchScreen(): there is no touch screen on the host
static void ov_touch_init(Cpu *c) {
    static volatile int32_t logged;
    (void)c;
    once(&logged, "hid: the game initialized the touch screen (none on this host)", 0);
}

// Touch screen states: the host has no touch screen, so state queries return 0 touches with increasing sampling numbers.
static volatile int64_t g_touch_sampling;

// void GetTouchScreenState<1>(TouchScreenState<1> *out): sampling number, then a count of 0 touches
static void ov_touch_state1(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::GetTouchScreenState: null output");
    memset(out, 0, 0x38);   // int64 sampling number, int32 count, int32 reserved, one 0x28-byte TouchState
    int64_t n = __atomic_add_fetch(&g_touch_sampling, 1, __ATOMIC_RELAXED);
    memcpy(out, &n, 8);
}

static void ov_touch_state1_detail(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    if (!out) { ret_x(c, 0x802); return; }
    memset(out, 0, 0x38);
    int64_t n = __atomic_add_fetch(&g_touch_sampling, 1, __ATOMIC_RELAXED);
    memcpy(out, &n, 8);
    ret_x(c, 0);
}

static void ov_touch_states1_public(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    int max = (int)arg_x(c, 1);
    if (!out || max <= 0) { ret_x(c, 0); return; }
    int count = max > 1 ? 1 : max;
    memset(out, 0, (size_t)count * 0x38);
    int64_t n = __atomic_add_fetch(&g_touch_sampling, (int64_t)count, __ATOMIC_RELAXED);
    for (int i = 0; i < count; i++) {
        int64_t sn = n - count + i + 1;
        memcpy(out + i * 0x38, &sn, 8);
    }
    ret_x(c, (uint64_t)(int64_t)count);
}

static void ov_touch_state16(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    if (!out) rt_fatal("nn::hid::GetTouchScreenState: null output");
    memset(out, 0, 0x290);
    int64_t n = __atomic_add_fetch(&g_touch_sampling, 1, __ATOMIC_RELAXED);
    memcpy(out, &n, 8);
}

static void ov_touch_state16_detail(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    if (!out) { ret_x(c, 0x802); return; }
    memset(out, 0, 0x290);
    int64_t n = __atomic_add_fetch(&g_touch_sampling, 1, __ATOMIC_RELAXED);
    memcpy(out, &n, 8);
    ret_x(c, 0);
}

static void ov_touch_states16_public(Cpu *c) {
    uint8_t *out = arg_p(c, 0);
    int max = (int)arg_x(c, 1);
    if (!out || max <= 0) { ret_x(c, 0); return; }
    int count = max > 16 ? 16 : max;
    memset(out, 0, (size_t)count * 0x290);
    int64_t n = __atomic_add_fetch(&g_touch_sampling, (int64_t)count, __ATOMIC_RELAXED);
    for (int i = 0; i < count; i++) {
        int64_t sn = n - count + i + 1;
        memcpy(out + i * 0x290, &sn, 8);
    }
    ret_x(c, (uint64_t)(int64_t)count);
}

static void ov_touch_states16_detail(Cpu *c) {
    int32_t *out_count = arg_p(c, 0);
    uint8_t *out = arg_p(c, 1);
    int max = (int)arg_x(c, 2);
    if (out_count) *out_count = 0;
    if (!out || max <= 0) { ret_x(c, 0); return; }
    int count = max > 16 ? 16 : max;
    memset(out, 0, (size_t)count * 0x290);
    int64_t n = __atomic_add_fetch(&g_touch_sampling, (int64_t)count, __ATOMIC_RELAXED);
    for (int i = 0; i < count; i++) {
        int64_t sn = n - count + i + 1;
        memcpy(out + i * 0x290, &sn, 8);
    }
    if (out_count) *out_count = count;
    ret_x(c, 0);
}

// void SetNpadJoyAssignmentModeDual(const NpadIdType &), SetNpadJoyAssignmentModeSingle(const NpadIdType &,
// NpadJoyDeviceType), Result MergeSingleJoyAsDualJoy(const NpadIdType &, const NpadIdType &): the host's one pad is
// always a full controller, so the assignment mode changes nothing
static void ov_joy_assignment(Cpu *c) { ret_x(c, 0); }
static void ov_hid_noop(Cpu *c) { (void)c; }
static void ov_hid_zero(Cpu *c) { ret_x(c, 0); }
static void ov_nmouse_types(Cpu *c) {
    uint32_t *out = arg_p(c, 0);
    if (out) *out = 0;
    ret_x(c, 0);
}
static void ov_nmouse_merged_handle(Cpu *c) {
    uint64_t *out = arg_p(c, 0);
    if (out) *out = 0;
    ret_x(c, 0);
}
static void ov_nmouse_states(Cpu *c) {
    int32_t *count = arg_p(c, 0);
    if (count) *count = 0;
    ret_x(c, 0);
}
static void ov_jcms_state(Cpu *c) {
    void *out = arg_p(c, 0);
    if (out) memset(out, 0, 32);
    ret_x(c, 0);
}

HOST_OVERRIDE("_ZN2nn3hid18StartSixAxisSensorERKNS0_19SixAxisSensorHandleE", ov_six_start);
HOST_OVERRIDE("_ZN2nn3hid17StopSixAxisSensorERKNS0_19SixAxisSensorHandleE", ov_six_stop);
HOST_OVERRIDE("_ZN2nn3hid25SetGyroscopeZeroDriftModeERKNS0_19SixAxisSensorHandleERKNS0_22GyroscopeZeroDriftModeE", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid6detail25SetGyroscopeZeroDriftModeENS0_19SixAxisSensorHandleENS0_22GyroscopeZeroDriftModeE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid29IsOunceVibrationDeviceMountedERKNS0_21VibrationDeviceHandleE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid22GetSensorFusionHandlesEPNS0_18SensorFusionHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid20FinalizeSensorFusionEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid16GetNmouseHandlesEPNS0_12NmouseHandleEij", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid21GetMergedNmouseHandleEPNS0_12NmouseHandleE", ov_nmouse_merged_handle);
HOST_OVERRIDE("_ZN2nn3hid15GetNmouseStatesEPiPNS0_11NmouseStateEiNS0_12NmouseHandleE", ov_nmouse_states);
HOST_OVERRIDE("_ZN2nn3hid14GetNmouseStateEPNS0_11NmouseStateENS0_12NmouseHandleE", ov_jcms_state);
HOST_OVERRIDE("_ZN2nn3hid16GetNmouseTypeSetEPNS_4util10BitFlagSetILi32ENS0_10NmouseTypeEEENS0_12NmouseHandleE", ov_nmouse_types);
HOST_OVERRIDE("_ZN2nn3hid26SetMergedNmouseSourceTypesENS_4util10BitFlagSetILi32ENS0_10NmouseTypeEEE", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid32SetNmouseButtonConfigJoyLeftJcmsERKNS0_29NmouseButtonConfigJoyLeftJcmsE", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid33SetNmouseButtonConfigJoyRightJcmsERKNS0_30NmouseButtonConfigJoyRightJcmsE", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid16InitializeNmouseEPvmii", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid16InitializeNmouseEPvmiiNS0_17NmousePointerTypeE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid6detail16InitializeNmouseEPvmiiNS0_17NmousePointerTypeE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid14FinalizeNmouseEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid6detail14FinalizeNmouseEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid14InitializeJcmsEPvm", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid6detail14InitializeJcmsEPvm", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid13GetJcmsHandleERKjRKNS0_8JcmsTypeE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid12GetJcmsStateEPNS0_9JcmsStateERKNS0_10JcmsHandleE", ov_jcms_state);
HOST_OVERRIDE("_ZN2nn3hid13GetJcmsStatesEPNS0_9JcmsStateEiRKNS0_10JcmsHandleE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid9StartJcmsERKNS0_10JcmsHandleE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid8StopJcmsERKNS0_10JcmsHandleE", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid12FinalizeJcmsEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid6detail12FinalizeJcmsEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid22SetNmousePointerRangesEii", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid24SetNmousePointerPositionENS0_12NmouseHandleEii", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid22GetSixAxisSensorStatesEPNS0_18SixAxisSensorStateEiRKNS0_19SixAxisSensorHandleE",
              ov_six_states_public);
HOST_OVERRIDE("_ZN2nn3hid18SendVibrationValueERKNS0_21VibrationDeviceHandleERKNS0_14VibrationValueE", ov_vib_send);
HOST_OVERRIDE("_ZN2nn3hid25InitializeVibrationDeviceERKNS0_21VibrationDeviceHandleE", ov_vib_init);
HOST_OVERRIDE("_ZN2nn3hid22GetVibrationDeviceInfoEPNS0_19VibrationDeviceInfoERKNS0_21VibrationDeviceHandleE", ov_vib_info);
HOST_OVERRIDE("_ZN2nn3hid21InitializeTouchScreenEv", ov_touch_init);
HOST_OVERRIDE("_ZN2nn3hid21InitializeTouchScreenEii", ov_touch_init);
HOST_OVERRIDE("_ZN2nn3hid6detail19FinalizeTouchScreenEv", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid6detail27SetTouchScreenConfigurationERKNS0_29TouchScreenConfigurationForNxE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid32SetTouchScreenConfigurationForNxERKNS0_29TouchScreenConfigurationForNxE", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid41EnableNxTouchScreenEmulationForTouchEnterEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid42DisableNxTouchScreenEmulationForTouchEnterEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid6detail41EnableNxTouchScreenEmulationForTouchEnterEb", ov_hid_zero);

HOST_OVERRIDE("_ZN2nn3hid19GetTouchScreenStateILm1EEEvPNS0_16TouchScreenStateIXT_EEE", ov_touch_state1);
HOST_OVERRIDE("_ZN2nn3hid6detail19GetTouchScreenStateILm1EEENS_6ResultEPNS0_16TouchScreenStateIXT_EEE", ov_touch_state1_detail);
HOST_OVERRIDE("_ZN2nn3hid20GetTouchScreenStatesILm1EEEiPNS0_16TouchScreenStateIXT_EEEi", ov_touch_states1_public);

HOST_OVERRIDE("_ZN2nn3hid19GetTouchScreenStateILm16EEEvPNS0_16TouchScreenStateIXT_EEE", ov_touch_state16);
HOST_OVERRIDE("_ZN2nn3hid6detail19GetTouchScreenStateILm16EEENS_6ResultEPNS0_16TouchScreenStateIXT_EEE", ov_touch_state16_detail);
HOST_OVERRIDE("_ZN2nn3hid20GetTouchScreenStatesILm16EEEiPNS0_16TouchScreenStateIXT_EEEi", ov_touch_states16_public);
HOST_OVERRIDE("_ZN2nn3hid6detail20GetTouchScreenStatesILm16EEENS_6ResultEPiPNS0_16TouchScreenStateIXT_EEEi", ov_touch_states16_detail);
HOST_OVERRIDE("_ZN2nn3hid28SetNpadJoyAssignmentModeDualERKj", ov_joy_assignment);
HOST_OVERRIDE("_ZN2nn3hid30SetNpadJoyAssignmentModeSingleERKj", ov_joy_assignment);
HOST_OVERRIDE("_ZN2nn3hid6detail30SetNpadJoyAssignmentModeSingleERKj", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid30SetNpadJoyAssignmentModeSingleERKjNS0_17NpadJoyDeviceTypeE", ov_joy_assignment);
HOST_OVERRIDE("_ZN2nn3hid21StartLrAssignmentModeEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid20StopLrAssignmentModeEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid23MergeSingleJoyAsDualJoyERKjS2_", ov_joy_assignment);

HOST_OVERRIDE("_ZN2nn3hid14InitializeNpadEv", ov_initialize_npad);
HOST_OVERRIDE("_ZN2nn3hid22SetSupportedNpadIdTypeEPKjm", ov_supported_ids);
HOST_OVERRIDE("_ZN2nn3hid24SetSupportedNpadStyleSetENS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE", ov_supported_styles);
HOST_OVERRIDE("_ZN2nn3hid15GetNpadStyleSetERKj", ov_style_set);
HOST_OVERRIDE("_ZN2nn3hid13GetNpadStatesEPNS0_16NpadFullKeyStateEiRKj", ov_states_full_key);
HOST_OVERRIDE("_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyDualStateEiRKj", ov_states_joy_dual);
HOST_OVERRIDE("_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyLeftStateEiRKj", ov_states_joy_left);
HOST_OVERRIDE("_ZN2nn3hid13GetNpadStatesEPNS0_17NpadJoyRightStateEiRKj", ov_states_joy_right);
HOST_OVERRIDE("_ZN2nn3hid13GetNpadStatesEPNS0_17NpadHandheldStateEiRKj", ov_states_handheld);
HOST_OVERRIDE("_ZN2nn3hid18SetNpadJoyHoldTypeENS0_15NpadJoyHoldTypeE", ov_hold_type);
HOST_OVERRIDE("_ZN2nn3hid18GetNpadJoyHoldTypeEv", ov_get_hold_type);
HOST_OVERRIDE("_ZN2nn3hid14DisconnectNpadERKj", ov_disconnect);
HOST_OVERRIDE("_ZN2nn3hid21ShowControllerSupportEPNS0_27ControllerSupportResultInfoERKNS0_20ControllerSupportArgE",
              ov_controller_support);
HOST_OVERRIDE("_ZN2nn3hid21ShowControllerSupportERKNS0_20ControllerSupportArgE",
              ov_controller_support_no_out);
HOST_OVERRIDE("_ZN2nn3hid15InitializeMouseEv", ov_initialize_mouse);
HOST_OVERRIDE("_ZN2nn3hid18InitializeKeyboardEv", ov_initialize_keyboard);
HOST_OVERRIDE("_ZN2nn3hid13GetMouseStateEPNS0_10MouseStateE", ov_mouse_state);
HOST_OVERRIDE("_ZN2nn3hid14GetMouseStatesEPNS0_10MouseStateEi", ov_mouse_states);
HOST_OVERRIDE("_ZN2nn3hid16GetKeyboardStateEPNS0_13KeyboardStateE", ov_keyboard_state);
HOST_OVERRIDE("_ZN2nn3hid17GetKeyboardStatesEPNS0_13KeyboardStateEi", ov_keyboard_states);
HOST_OVERRIDE("_ZN2nn3hid25GetVibrationDeviceHandlesEPNS0_21VibrationDeviceHandleEiRKjNS_4util10BitFlagSetILi32ENS0_"
              "12NpadStyleTagEEE", ov_vibration_handles);
HOST_OVERRIDE("_ZN2nn3hid23GetSixAxisSensorHandlesEPNS0_19SixAxisSensorHandleEiRKjNS_4util10BitFlagSetILi32ENS0_"
              "12NpadStyleTagEEE", ov_six_axis_handles);
HOST_OVERRIDE("_ZN2nn3hid6detail25InitializeVibrationDeviceERKNS0_21VibrationDeviceHandleE", ov_vib_init);
HOST_OVERRIDE("_ZN2nn3hid6detail18SendVibrationValueERKNS0_21VibrationDeviceHandleERKNS0_14VibrationValueE", ov_vib_send);
HOST_OVERRIDE("_ZN2nn3hid6detail19SendVibrationValuesEPKNS0_21VibrationDeviceHandleEPKNS0_14VibrationValueEi",
              ov_vib_send_many);
HOST_OVERRIDE("_ZN2nn3hid6detail23GetActualVibrationValueEPNS0_14VibrationValueERKNS0_21VibrationDeviceHandleE",
              ov_vib_actual);
HOST_OVERRIDE("_ZN2nn3hid6detail22GetVibrationDeviceInfoEPNS0_19VibrationDeviceInfoERKNS0_21VibrationDeviceHandleE",
              ov_vib_info);
HOST_OVERRIDE("_ZN2nn3hid6detail24IsVibrationDeviceMountedEPbRKNS0_21VibrationDeviceHandleE", ov_vib_mounted);
HOST_OVERRIDE("_ZN2nn3hid6detail20IsVibrationPermittedEPb", ov_vib_permitted);
HOST_OVERRIDE("_ZN2nn3hid6detail15PermitVibrationEb", ov_vib_permit);
HOST_OVERRIDE("_ZN2nn3hid6detail18StartSixAxisSensorERKNS0_19SixAxisSensorHandleE", ov_six_start);
HOST_OVERRIDE("_ZN2nn3hid6detail17StopSixAxisSensorERKNS0_19SixAxisSensorHandleE", ov_six_stop);
HOST_OVERRIDE("_ZN2nn3hid6detail22GetSixAxisSensorStatesEPiPNS0_18SixAxisSensorStateEiRKNS0_19SixAxisSensorHandleE",
              ov_six_states);
HOST_OVERRIDE("_ZN2nn3hid6detail21GetSixAxisSensorStateEPNS0_18SixAxisSensorStateERKNS0_19SixAxisSensorHandleE",
              ov_six_state);

HOST_OVERRIDE("_ZN2nn3hid12GetNpadStateEPNS0_16NpadFullKeyStateERKj", ov_state_full_key);
HOST_OVERRIDE("_ZN2nn3hid12GetNpadStateEPNS0_16NpadJoyDualStateERKj", ov_state_joy_dual);
HOST_OVERRIDE("_ZN2nn3hid12GetNpadStateEPNS0_16NpadJoyLeftStateERKj", ov_state_joy_left);
HOST_OVERRIDE("_ZN2nn3hid12GetNpadStateEPNS0_17NpadJoyRightStateERKj", ov_state_joy_right);
HOST_OVERRIDE("_ZN2nn3hid12GetNpadStateEPNS0_17NpadHandheldStateERKj", ov_state_handheld);
HOST_OVERRIDE("_ZN2nn3hid21GetSixAxisSensorStateEPNS0_18SixAxisSensorStateERKNS0_19SixAxisSensorHandleE", ov_six_state);
HOST_OVERRIDE("_ZN2nn3hid24GetSupportedNpadStyleSetEv", ov_get_supported_styles);
HOST_OVERRIDE("_ZN2nn3hid29SetNpadHandheldActivationModeENS0_26NpadHandheldActivationModeE", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid6detail29SetNpadHandheldActivationModeENS0_26NpadHandheldActivationModeE", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid18SwapNpadAssignmentERKjS2_", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid24ShowControllerStrapGuideEv", ov_hid_noop);
HOST_OVERRIDE("_ZN2nn3hid22GetNpadControllerColorEPNS0_19NpadControllerColorERKj", ov_controller_color);
HOST_OVERRIDE("_ZN2nn3hid22GetNpadControllerColorEPNS0_19NpadControllerColorES2_RKj", ov_controller_color_dual);
HOST_OVERRIDE("_ZN2nn3hid20ControllerSupportArg10SetDefaultEv", ov_controller_support_arg_default);
static void ov_bind_style_set_event(Cpu *c) {
    const uint32_t *idp = arg_p(c, 0);
    uint64_t ev = arg_x(c, 1);
    int clear_mode = (int)arg_x(c, 2);
    if (ev) {
        kern_bind_system_event(c, ev, clear_mode == 1);
        if (idp) {
            int idx = npad_event_idx(*idp);
            if (idx >= 0) {
                plat_mutex_lock(&lock);
                style_events[idx] = ev;
                plat_mutex_unlock(&lock);
            }
        }
    }
}
static void ov_hid_one(Cpu *c) { ret_x(c, 1); }

HOST_OVERRIDE("_ZN2nn3hid27BindNpadStyleSetUpdateEventERKjPNS_2os15SystemEventTypeENS3_14EventClearModeE", ov_bind_style_set_event);
HOST_OVERRIDE("_ZN2nn3hid21IsSixAxisSensorAtRestERKNS0_19SixAxisSensorHandleE", ov_hid_one);
HOST_OVERRIDE("_ZN2nn3hid20GetNpadJoyAssignmentERKj", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid29GetNpadHandheldActivationModeEv", ov_hid_zero);
HOST_OVERRIDE("_ZN2nn3hid29GetNpadJoyIconDecorationColorEPNS0_26NpadJoyIconDecorationColorERKj", ov_controller_color);
HOST_OVERRIDE("_ZN2nn3hid29GetNpadJoyIconDecorationColorEPNS0_26NpadJoyIconDecorationColorES2_RKj", ov_controller_color_dual);
HOST_OVERRIDE("_ZN2nn3hid30SetNpadJoyAssignmentModeSingleEPjRKjNS0_17NpadJoyDeviceTypeE", ov_hid_zero);
