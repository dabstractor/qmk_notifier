#pragma once
#include <stdbool.h>
#include "os_detection.h"   // header-only: module uses os_variant_t TYPE only,
                          // never calls detected_host_os() (§5.1, §2 F8.2)
typedef void (*callback_t)(void);
typedef struct {
    const char *pattern;
    callback_t on_enable;
    callback_t on_disable;
    const bool case_sensitive;
} command_map_t;
typedef struct {
    const char *pattern;
    const int layer;
    const bool case_sensitive;
} layer_map_t;
typedef struct {
    const char *name;
    callback_t  on_enable;
    callback_t  on_disable;   /* may be NULL */
} host_callback_t;

// Forward declarations - implementation provided in notifier.c
command_map_t* get_command_map(void);
size_t get_command_map_size(void);
layer_map_t* get_layer_map(void);
size_t get_layer_map_size(void);
// The last complete host context, "classname<GS>title", exactly as received
// (empty before the first one). For other modules to match against with
// match_pattern() — e.g. leader_layers.c's L_APP blocks.
const char* notifier_current_context(void);
// Glob match of pattern against message. A pattern with the GS delimiter must
// match both halves (class and title); without it, only the class half.
bool match_pattern(const char *pattern, const char *message, bool case_sensitive);
// The OS selector — pushed from the keymap (§8.7). os_variant_t comes from
// os_detection.h (included above). ONLY public OS entry point (§2 F8.2).
void notifier_set_os(os_variant_t os);
// F18 mod-tap-assist flush hook — WEAK no-op default in notifier.c; a keymap
// opts in by defining it (e.g. calling its engine's flush). The module ships
// no tap/hold behavior (§4.6 / MOD_TAP_ASSIST §5.1).
void notifier_on_mouse_activity(uint8_t kind);
// Host-callback registry accessors (user overrides via DEFINE_HOST_CALLBACKS;
// module provides weak {NULL,0} defaults — §14). ID = array index.
host_callback_t* get_host_callbacks(void);
size_t           get_host_callbacks_size(void);

#define GS_DELIMITER "\x1D"  // ASCII 29 (Group Separator)
#define ETX_TERMINATOR "\x03"  // ASCII 3 (End of Text)
#define WINDOW_TITLE(classname, title) classname GS_DELIMITER title
#define WT(...) WINDOW_TITLE(__VA_ARGS__)

// ---- Host-Side Rules & Typed Commands (§4.6 / §14) ----------------------
// Wire discriminator: data[2] == 0xF0 => typed command (§4.6). Never begins a
// real matched string (sanitizer allows 0x20-0x7E), so legacy strings coexist.
#define NOTIFY_CMD_DISCRIMINATOR      0xF0   // §4.6 / §16
// Typed-response marker (>=2), distinct from legacy match-bool 0/1 (§4.6).
#define NOTIFY_RESPONSE_MARKER        0x51   // §4.6 / §16
// Typed command ids (§4.6 command table; 0x04 reserved for VIA-coexist).
#define NOTIFY_CMD_QUERY_INFO         0x01   // §4.6
#define NOTIFY_CMD_QUERY_CALLBACK     0x02   // §4.6
#define NOTIFY_CMD_SET_OS             0x03   // §4.6 / §4.7
#define NOTIFY_CMD_APPLY_HOST_CONTEXT 0x05   // §4.6 / §14
#define NOTIFY_CMD_MOUSE_ACTIVITY     0x06   // §4.6 / F18 (mod-tap assist)
// Protocol version: 1 = legacy string-only; 2 = typed-command capable (§4.6).
#define NOTIFY_PROTO_VER              2      // §4.6
// feature_flags BIT positions (§4.6); notifier.c builds the mask at runtime:
//   0x01 | (get_host_callbacks_size()>0 ? 0x02 : 0) | 0x08 (MOUSE_ACTIVITY — always)
#define NOTIFY_FEATURE_APPLY_HOST_CONTEXT 0x01  // §4.6
#define NOTIFY_FEATURE_CALLBACK_REGISTRY  0x02  // §4.6
#define NOTIFY_FEATURE_VIA_COEXIST        0x04  // §4.6 (reserved)
#define NOTIFY_FEATURE_MOUSE_ACTIVITY     0x08  // §4.6 / F18 — always advertised
// ---- Mod-Tap Assist kinds (F18, §4.6 / MOD_TAP_ASSIST §5.1) -------------
// bitflags; reserved bits legal on the wire; forwarded VERBATIM (never
// validated) so future kinds need no firmware change.
#define NOTIFIER_MOUSE_WHEEL_V 0x01
#define NOTIFIER_MOUSE_WHEEL_H 0x02
#define NOTIFIER_MOUSE_BUTTON  0x04
// Host-callback registry cap (§14) — bounds host_cb_enabled[] in notifier.c.
#define HOST_CALLBACK_MAX              32     // §14
// Host layers reserved >= 224 so they resolve above board layers (§14/§16;
// 255 = LAYER_UNSET, defined in notifier.c).
#define HOST_LAYER_BASE                224    // §14 / §16

// Named host-callback registry (§14). ID = array index, stable per build;
// the host re-queries names on reconnect so cross-flash renumbering is
// harmless. Omitting this macro => weak {NULL,0} defaults (notifier.c) =>
// callback_count=0, feature bit 0x02 clear; module behaves identically to today.
#define DEFINE_HOST_CALLBACKS(...) \
    host_callback_t user_host_callbacks[] = __VA_ARGS__; \
    const size_t user_host_callbacks_size = sizeof(user_host_callbacks) / sizeof(user_host_callbacks[0]); \
    host_callback_t* get_host_callbacks(void) { return user_host_callbacks; } \
    size_t get_host_callbacks_size(void) { return user_host_callbacks_size; }

// Define macros to create the maps
#define DEFINE_SERIAL_COMMANDS(...) \
    command_map_t user_command_map[] = __VA_ARGS__; \
    const size_t user_command_map_size = sizeof(user_command_map) / sizeof(user_command_map[0]); \
    command_map_t* get_command_map(void) { return user_command_map; } \
    size_t get_command_map_size(void) { return user_command_map_size; }

#define DEFINE_SERIAL_LAYERS(...) \
    layer_map_t user_layer_map[] = __VA_ARGS__; \
    const size_t user_layer_map_size = sizeof(user_layer_map) / sizeof(user_layer_map[0]); \
    layer_map_t* get_layer_map(void) { return user_layer_map; } \
    size_t get_layer_map_size(void) { return user_layer_map_size; }

// OS-specific map-definition macros (multi-OS overlay, §2 F8 / §5.5).
//
// Naming contract: `os` is an os_variant_t ENUMERATOR token (OS_LINUX,
// OS_WINDOWS, OS_MACOS, OS_IOS). The ##os paste mangles it into the symbols
// _notifier_command_map_OS_MACOS, _notifier_get_command_map_OS_MACOS,
// _notifier_get_command_map_OS_MACOS_size, etc. These EXACT names are what
// notifier.c provides as weak defaults and what its select_*_map_os() switch
// references (§8.3). A typo here = link failure. The keymap never calls these
// directly (internal linkage contract, §5.5).
//
// OS_UNSURE has NO OS-specific map by design (§2 F8.6): do not pass it here.
//
// Row-struct parity: a row has the SAME shape as the default macro
// ({ pattern, on_enable, on_disable, case_sensitive? } for commands;
//  { pattern, layer, case_sensitive? } for layers); an omitted trailing
//  case_sensitive zero-fills to false (§5.4).
//
// Selection rule (§2 F8.4/F8.5): at dispatch, for EACH map type the OS-specific
// map for current_os is scanned FIRST; a match wins and the default map is NOT
// consulted. If no OS map exists (or matches nothing) the default is scanned.
// The command and layer tracks make this decision INDEPENDENTLY. OS_UNSURE ⇒
// default only.
#define DEFINE_SERIAL_COMMANDS_OS(os, ...) \
    command_map_t _notifier_command_map_##os[] = __VA_ARGS__; \
    const size_t  _notifier_command_map_##os##_size = \
        sizeof(_notifier_command_map_##os) / sizeof(_notifier_command_map_##os[0]); \
    command_map_t* _notifier_get_command_map_##os(void) { \
        return _notifier_command_map_##os; \
    } \
    size_t _notifier_get_command_map_##os##_size(void) { \
        return _notifier_command_map_##os##_size; \
    }

#define DEFINE_SERIAL_LAYERS_OS(os, ...) \
    layer_map_t _notifier_layer_map_##os[] = __VA_ARGS__; \
    const size_t  _notifier_layer_map_##os##_size = \
        sizeof(_notifier_layer_map_##os) / sizeof(_notifier_layer_map_##os[0]); \
    layer_map_t* _notifier_get_layer_map_##os(void) { \
        return _notifier_layer_map_##os; \
    } \
    size_t _notifier_get_layer_map_##os##_size(void) { \
        return _notifier_layer_map_##os##_size; \
    }

void activate_layer(uint8_t layer);
void deactivate_layer(void);

// From QMK
void raw_hid_receive(uint8_t* data, uint8_t length);
void hid_notify(uint8_t* data, uint8_t length);
