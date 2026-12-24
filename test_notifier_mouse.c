/* test_notifier_mouse.c — MOUSE_ACTIVITY (0x06) host test, OVERRIDE flavor (F18).
 *
 * Stub-compiles notifier.c and drives typed command reports through the PUBLIC
 * hid_notify entry, asserting the [0x51][cmd_id][payload…] responses (§4.6) via
 * stub_get_last_response(). Follows the EXACT pattern of test_notifier_host.c
 * (file-scope helpers, CK macro, PASS:/FAIL: lines, summary, return g_fail?1:0);
 * the runner greps `grep -c '^FAIL:'`.
 *
 * WHY A SEPARATE DRIVER (weak-resolution gotcha): THIS file defines a STRONG
 * notifier_on_mouse_activity() recorder, which replaces notifier.c's
 * __attribute__((weak)) no-op default at LINK time. Weak symbols resolve per
 * binary, so every 0x06 in this driver acks 1 — the ack=0 / no-override flavor
 * is untestable here and lives in test_notifier_dispatch.c (which defines
 * nothing and links the weak default). One flavor per binary.
 *
 * This slice (P1.M3.T1.S1) covers the F18 mod-tap-assist wire contract
 * (§4.6 / MOD_TAP_ASSIST §5.1):
 *   (a)  VERBATIM-kind dispatch matrix — kinds 0x01/0x02/0x04/0x07/0xFF/0x03
 *        each reach the recorder UNMODIFIED, reply [0x51][0x06][ack=1].
 *        kind 0x03 (wheel-v|wheel-h) collides with the ETX terminator byte:
 *        it only survives because typed_fixed_arg_bytes() registers 0x06 as
 *        carrying 1 fixed literal arg — without that registration the frame
 *        would truncate at the 0x03 and nothing would dispatch.
 *        kind 0xFF proves unknown/reserved bits still invoke the hook
 *        (forward-compat: the dispatch NEVER validates kind).
 *   (b)  QUERY_INFO — feature_flags bit 0x08 (NOTIFY_FEATURE_MOUSE_ACTIVITY)
 *        advertised WITH an override linked; proto_ver still 2 (unchanged).
 *   (c)  repeat kind — per-event hook, no dedupe (two events ⇒ two calls).
 *
 * Build (PRD §11.1):
 *   gcc -DQMK_KEYBOARD_H='"qmk_keyboard_stub.h"' -Iqmk_stubs -I. \
 *       notifier.c qmk_stubs/qmk_stubs.c test_notifier_mouse.c -std=c99
 */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "notifier.h"

/* Non-static entry points implemented in notifier.c (which #includes pattern_match.c). */
void hid_notify(uint8_t *data, uint8_t length);

/* Test-harness observables in qmk_stubs.c — MANUAL EXTERN (F6 convention; NOT a
 * header). Returns the last 32-byte raw_hid_send capture: [0]=0x51 marker,
 * [1]=cmd echo, [2..]=payload, tail zero-padded. */
const uint8_t *stub_get_last_response(void);

/* --- THE OVERRIDE RECORDER (makes THIS whole driver ack=1) ---
 * Strong definition beats notifier.c's weak default at link time. It must NOT
 * touch notifier.c's mouse_hook_overridden flag (it can't — file-static), so
 * the dispatch's assume-override flag stays true ⇒ ack=1. */
static uint8_t mouse_rec_kind  = 0;
static int     mouse_rec_calls = 0;
void notifier_on_mouse_activity(uint8_t kind) {   /* strong def beats weak default */
    mouse_rec_calls++;
    mouse_rec_kind = kind;
}

static int g_pass = 0, g_fail = 0;
#define CK(cond, name) do { \
    if (cond) { g_pass++; printf("PASS: %s\n", name); } \
    else      { g_fail++; printf("FAIL: %s\n", name); } \
} while (0)

/* send a single-report typed command [0x81][0x9F][0xF0][cmd_id][args…][0x03],
 * drive it through hid_notify, and return the captured 32-byte response.
 * §4.6 ETX framing; single-report (verbatim copy of test_notifier_host.c). */
static const uint8_t *send_typed(uint8_t cmd_id, const uint8_t *args, uint8_t nargs) {
    uint8_t rep[32];
    memset(rep, 0, sizeof(rep));
    rep[0] = 0x81; rep[1] = 0x9F; rep[2] = NOTIFY_CMD_DISCRIMINATOR; /* 0xF0 */
    rep[3] = cmd_id;
    for (uint8_t i = 0; i < nargs; i++) rep[4 + i] = args[i];
    rep[4 + nargs] = ETX_TERMINATOR[0];                              /* 0x03 */
    hid_notify(rep, 32);
    return stub_get_last_response();
}

int main(void) {
    /* ===== (a) VERBATIM-kind dispatch matrix — reply [0x51][0x06][ack=1] ===== */
    {
        const uint8_t kind = NOTIFIER_MOUSE_WHEEL_V;   /* 0x01 */
        mouse_rec_kind = 0; mouse_rec_calls = 0;
        const uint8_t *r = send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(r[0] == NOTIFY_RESPONSE_MARKER && r[1] == NOTIFY_CMD_MOUSE_ACTIVITY,
           "kind 0x01: [0x51][0x06] marker + cmd echo [§4.6]");
        CK(r[2] == 0x01,
           "kind 0x01: ack=1 (hook override linked) [F18]");
        CK(mouse_rec_calls == 1 && mouse_rec_kind == kind,
           "kind 0x01: recorder invoked once with VERBATIM kind [F18]");
    }
    {
        const uint8_t kind = NOTIFIER_MOUSE_WHEEL_H;   /* 0x02 */
        mouse_rec_kind = 0; mouse_rec_calls = 0;
        const uint8_t *r = send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(r[0] == NOTIFY_RESPONSE_MARKER && r[1] == NOTIFY_CMD_MOUSE_ACTIVITY,
           "kind 0x02: [0x51][0x06] marker + cmd echo [§4.6]");
        CK(r[2] == 0x01,
           "kind 0x02: ack=1 (hook override linked) [F18]");
        CK(mouse_rec_calls == 1 && mouse_rec_kind == kind,
           "kind 0x02: recorder invoked once with VERBATIM kind [F18]");
    }
    {
        const uint8_t kind = NOTIFIER_MOUSE_BUTTON;    /* 0x04 */
        mouse_rec_kind = 0; mouse_rec_calls = 0;
        const uint8_t *r = send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(r[0] == NOTIFY_RESPONSE_MARKER && r[1] == NOTIFY_CMD_MOUSE_ACTIVITY,
           "kind 0x04: [0x51][0x06] marker + cmd echo [§4.6]");
        CK(r[2] == 0x01,
           "kind 0x04: ack=1 (hook override linked) [F18]");
        CK(mouse_rec_calls == 1 && mouse_rec_kind == kind,
           "kind 0x04: recorder invoked once with VERBATIM kind [F18]");
    }
    {
        const uint8_t kind = 0x07;                     /* all three bits set */
        mouse_rec_kind = 0; mouse_rec_calls = 0;
        const uint8_t *r = send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(r[0] == NOTIFY_RESPONSE_MARKER && r[1] == NOTIFY_CMD_MOUSE_ACTIVITY,
           "kind 0x07: [0x51][0x06] marker + cmd echo [§4.6]");
        CK(r[2] == 0x01,
           "kind 0x07: ack=1 (hook override linked) [F18]");
        CK(mouse_rec_calls == 1 && mouse_rec_kind == kind,
           "kind 0x07: recorder invoked once with VERBATIM kind [F18]");
    }
    {
        /* 0xFF — unknown/reserved bits: the dispatch must NOT validate or mask
         * kind; verbatim forwarding IS the forward-compat contract (F18). */
        const uint8_t kind = 0xFF;
        mouse_rec_kind = 0; mouse_rec_calls = 0;
        const uint8_t *r = send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(r[0] == NOTIFY_RESPONSE_MARKER && r[1] == NOTIFY_CMD_MOUSE_ACTIVITY,
           "kind 0xFF: [0x51][0x06] marker + cmd echo (reserved bits accepted) [§4.6/F18]");
        CK(r[2] == 0x01,
           "kind 0xFF: ack=1 — unknown/reserved bits still invoke the hook (forward-compat) [F18]");
        CK(mouse_rec_calls == 1 && mouse_rec_kind == kind,
           "kind 0xFF: recorder invoked once with VERBATIM kind, no masking [F18]");
    }
    {
        /* 0x03 — the ETX-collision kind (wheel-v|wheel-h). The 0x03 payload
         * byte must be consumed as a LITERAL by the reassembler (typed_fixed_
         * arg_bytes registers 0x06 => +1 literal after cmd_id), NOT as the ETX
         * terminator: without that registration the frame would truncate here
         * (len=2, guard fires, no-payload ack) and NOTHING would dispatch. */
        const uint8_t kind = 0x03;
        mouse_rec_kind = 0; mouse_rec_calls = 0;
        const uint8_t *r = send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(r[0] == NOTIFY_RESPONSE_MARKER && r[1] == NOTIFY_CMD_MOUSE_ACTIVITY,
           "kind 0x03 (ETX collision): [0x51][0x06] marker + cmd echo — frame NOT truncated [§4.6]");
        CK(r[2] == 0x01 && r[3] == 0x00,
           "kind 0x03 (ETX collision): ack=1 dispatched + zero-padded tail [F18]");
        CK(mouse_rec_calls == 1 && mouse_rec_kind == kind,
           "kind 0x03 (ETX collision): recorder got the literal kind byte [G2/arg-table]");
    }

    /* ===== (b) QUERY_INFO — feature bit 0x08 WITH an override linked ===== */
    {
        const uint8_t *r = send_typed(NOTIFY_CMD_QUERY_INFO, NULL, 0);
        CK(r[0] == NOTIFY_RESPONSE_MARKER && r[1] == NOTIFY_CMD_QUERY_INFO,
           "(b) QUERY_INFO [0x51][0x01] marker + cmd echo [§4.6]");
        CK(r[2] == NOTIFY_PROTO_VER,
           "(b) QUERY_INFO r[2]=proto_ver=2 (unchanged) [§4.6]");
        CK(r[3] & NOTIFY_FEATURE_MOUSE_ACTIVITY,
           "(b) QUERY_INFO feature_flags advertises 0x08 WITH a hook override linked [F18]");
    }

    /* ===== (c) Repeat a kind — per-event hook, NO dedupe ===== */
    {
        mouse_rec_kind = 0; mouse_rec_calls = 0;
        const uint8_t kind = NOTIFIER_MOUSE_BUTTON;    /* 0x04, twice */
        (void)send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        (void)send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(mouse_rec_calls == 2 && mouse_rec_kind == kind,
           "(c) two 0x06 events ⇒ hook called twice (per-event, no dedupe) [F18]");
    }

    printf("\nTotal tests run: %d / passed: %d / failed: %d\n", g_pass+g_fail, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
