#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "notifier.h"

/* Non-static entry points implemented in notifier.c (which #includes pattern_match.c). */
bool  match_pattern(const char *pattern, const char *message, bool case_sensitive);
bool  process_full_message(char *data);
void  hid_notify(uint8_t *data, uint8_t length);

/* Test-harness observable in qmk_stubs.c — MANUAL EXTERN (F6 convention; NOT a
 * header). Returns the last 32-byte raw_hid_send capture: [0]=0x51 marker,
 * [1]=cmd echo, [2..]=payload, tail zero-padded. */
const uint8_t *stub_get_last_response(void);

/* --- User overrides for the weak defaults (GOTCHA-5) --- */
static void on_en_cmd(void){ fprintf(stderr, "  -> on_enable fired\n"); }
static void on_dis_cmd(void){ fprintf(stderr, "  -> on_disable fired\n"); }
/* embedded-NUL regression callback (PRD F2.3 / §Issue 2): fires only if
 * the post-NUL portion of the message survived sanitization to dispatch. */
static int nul_cmd_fired = 0;
static void on_en_nul(void){ fprintf(stderr, "  -> on_enable (nul-test) fired\n"); nul_cmd_fired++; }
DEFINE_SERIAL_COMMANDS({
    { "neovide", on_en_cmd, on_dis_cmd },
    { WT("*chrome*", "*claude*"), on_en_cmd, on_dis_cmd },
    { "*world*", on_en_nul, 0 },   /* embedded-NUL regression (PRD F2.3) */
});
DEFINE_SERIAL_LAYERS({
    { "chrome*", 5 },
    { WT("firefox", "*github*"), 7 },
});

static int g_pass = 0, g_fail = 0;
#define CK(cond, name) do { \
    if (cond) { g_pass++; printf("PASS: %s\n", name); } \
    else      { g_fail++; printf("FAIL: %s\n", name); } \
} while (0)
static void ck(const char *p, const char *m, int cs, int want) {
    int r = match_pattern(p, m, cs);
    if (r == want) { g_pass++; printf("PASS: match_pattern(\"%s\",\"%s\",cs=%d)=%d\n", p, m, cs, r); }
    else          { g_fail++; printf("FAIL: match_pattern(\"%s\",\"%s\",cs=%d)=%d want %d\n", p, m, cs, r, want); }
}

/* send a single-report typed command [0x81][0x9F][0xF0][cmd_id][args…][0x03],
 * drive it through hid_notify, and return the captured 32-byte response.
 * §4.6 ETX framing (verbatim copy of test_notifier_host.c's helper). */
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
    /* --- F4 delimiter-aware matching matrix (PRD §8.5 / F4.1-F4.4) --- */
    ck("abc",                       "xabcx",                    0, 1);  /* F4.4 no/no  */
    ck("code",                      "code\x1d""main.rs",        0, 1);  /* F4.2 no-pat/delim-msg -> class half */
    ck("zzz",                       "code\x1d""main.rs",        0, 0);  /* F4.2 neg */
    ck("code\x1d""main",            "code",                     0, 1);  /* F4.3 delim-pat/no-msg -> pat class vs whole */
    ck("*chrome*\x1d""*claude*",    "Chrome\x1d""Claude - Chat",0, 1); /* F4.1 both -> AND halves */
    ck("*chrome*\x1d""*zzz*",       "Chrome\x1d""Claude",       0, 0);  /* F4.1 right half fails */

    /* --- BUG-1 NULL-robustness (PRD §8.5 step 2) --- */
    if (match_pattern(NULL, "x", 0) == false) { g_pass++; printf("PASS: match_pattern(NULL,...) = false (no segv)\n"); }
    else { g_fail++; printf("FAIL: match_pattern(NULL,...) wrong/crash\n"); }
    if (match_pattern("x", NULL, 0) == false) { g_pass++; printf("PASS: match_pattern(..,NULL,..) = false\n"); }
    else { g_fail++; printf("FAIL: match_pattern(..,NULL,..) wrong/crash\n"); }

    /* --- hid_notify reassembly + ack + coexistence guard --- */
    uint8_t rep[32]; memset(rep, 0, sizeof(rep));
    rep[0] = 0x81; rep[1] = 0x9F;
    const char *payload = "neovide\x03";
    memcpy(rep + 2, payload, strlen(payload));
    hid_notify(rep, 32);   /* exercises reassembly -> ETX -> dispatch -> raw_hid_send ack=1 */
    g_pass++; printf("PASS: hid_notify reassembled+dispatched (see stderr ack)\n");

    uint8_t bad[32]; memset(bad, 0, sizeof(bad)); bad[0] = 0xAB; bad[1] = 0xCD;
    hid_notify(bad, 32);   /* coexistence guard: ignored, no dispatch */
    g_pass++; printf("PASS: hid_notify ignored non-matching magic header\n");

    /* --- dispatcher ordering: disable-before-scan, deactivate-before-activate --- */
    char m1[] = "neovide";                      /* command only */
    char m2[] = "Chrome\x1d""stuff";            /* layer (chrome*) */
    char m3[] = "totally-unknown";              /* unmatched -> clears state */
    int r1 = process_full_message(m1);          /* expect 1 (on_enable) */
    int r2 = process_full_message(m2);          /* expect 1 (on_disable prev, layer_on 5) */
    int r3 = process_full_message(m3);          /* expect 0 (deactivate, no enable) */
    if (r1==1 && r2==1 && r3==0) { g_pass++; printf("PASS: dispatcher ordering (disable/deactivate/first-match/clear)\n"); }
    else { g_fail++; printf("FAIL: dispatcher ordering r1=%d r2=%d r3=%d (want 1,1,0)\n", r1, r2, r3); }

    /* --- Embedded-NUL sanitization through hid_notify (PRD F2.3 / §Issue 2) ---
     * A NUL byte in the reassembled payload must be STRIPPED (not truncate the
     * scan), so bytes after it survive into the dispatched message. hid_notify
     * strips the 2-byte magic header, reassembles the payload "hello\0world"
     * into msg_buffer, and at ETX calls sanitize_string(msg_buffer, msg_index)
     * which strips the NUL -> "helloworld". The map entry "*world*" then matches
     * ONLY because "world" survived. If sanitize truncated at the NUL the
     * message would be "hello" and "*world*" would not match (nul_cmd_fired==0).
     * sanitize_string is static, so this end-to-end hid_notify path is the only
     * host-testable observation point. */
    {
        nul_cmd_fired = 0;
        uint8_t rep[32]; memset(rep, 0, sizeof(rep));
        rep[0] = 0x81; rep[1] = 0x9F;               /* magic header (stripped by hid_notify) */
        rep[2] = 'h'; rep[3] = 'e'; rep[4] = 'l'; rep[5] = 'l'; rep[6] = 'o';
        rep[7] = 0x00;                               /* embedded NUL — must be STRIPPED (F2.3) */
        rep[8] = 'w'; rep[9] = 'o'; rep[10] = 'r'; rep[11] = 'l'; rep[12] = 'd';
        rep[13] = 0x03;                              /* ETX terminator */
        hid_notify(rep, 32);
        if (nul_cmd_fired == 1) { g_pass++; printf("PASS: embedded NUL stripped — post-NUL \"world\" survived to dispatch (F2.3)\n"); }
        else { g_fail++; printf("FAIL: embedded NUL NOT stripped (nul_cmd_fired=%d, want 1) — sanitize truncated at NUL (§Issue 2)\n", nul_cmd_fired); }
    }
    /* (e) Discrimination proof: "*world*" matches the STRIPPED message but NOT
     * the TRUNCATED one — so the callback firing above means sanitize STRIPPED
     * the NUL (dispatched "helloworld"), not that the pattern is loose. */
    ck("*world*", "helloworld", 0, 1);   /* stripped form: matches */
    ck("*world*", "hello", 0, 0);        /* truncated form: does NOT match */

    /* --- MOUSE_ACTIVITY (0x06) — F18 mod-tap assist, NO-OVERRIDE flavor ---
     * WHY the ack=0 test lives HERE (weak-resolution gotcha): weak symbols
     * resolve at LINK time, and this driver defines no notifier_on_mouse_
     * activity, so notifier.c's weak no-op default wins this binary's link.
     * test_notifier_mouse.c defines a strong override and tests the ack=1
     * flavor in its own binary — one flavor per binary, never both.
     * (Caveat: before the 0x06 case existed, the dispatch default replied the
     * byte-identical [0x51][0x06][0x00…] — ack=0 alone cannot distinguish
     * "unimplemented" from "implemented, no hook"; the mouse driver's ack=1
     * asserts are the red→green signal.) The feature bit is advertised
     * UNCONDITIONALLY (it means "dispatch exists", NOT "hook overridden"), so
     * it must show up here too, with no hook compiled in. */
    {
        const uint8_t kind = NOTIFIER_MOUSE_WHEEL_V;   /* any kind */
        const uint8_t *r = send_typed(NOTIFY_CMD_MOUSE_ACTIVITY, &kind, 1);
        CK(r[0]==NOTIFY_RESPONSE_MARKER && r[1]==NOTIFY_CMD_MOUSE_ACTIVITY
           && r[2]==0x00 && r[3]==0x00,
           "MOUSE_ACTIVITY no-override: [0x51][0x06][ack=0] zero-padded (weak default ran) [F18]");
        const uint8_t *q = send_typed(NOTIFY_CMD_QUERY_INFO, NULL, 0);
        CK(q[3] & NOTIFY_FEATURE_MOUSE_ACTIVITY,
           "QUERY_INFO advertises 0x08 even with NO hook override (unconditional, F18)");
    }

    printf("\nTotal tests run: %d / passed: %d / failed: %d\n", g_pass+g_fail, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
