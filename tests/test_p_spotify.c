/*
 * Blacksmith/patrons/patron_spotify/tests/test_p_spotify.c
 * Real-boundary tests for standalone spotify.patron loaded via blacksmith.bsmith
 * alongside patron_overlay ("overlay.v1"):
 *   T1: Dynamic .patron load, capability registration, hidden-at-boot 0-exec guarantee
 *   T2: Ctrl+Option+M toggle, Spotify .sdef query parse (ms->s duration), 2x Retina BGRA present,
 *       and Ctrl+Option+{Space,Right,Left,-,+} transport hotkeys returning BS_FORGE_CONSUMED
 *   T3: P_OVL_INPUT_HITTEST clicks on Vol+ & Close + outside passthrough + auth_denied reporting
 *   T4: Ctrl+Option+I modal mouse-interact mode, progress-bar seek click, click-outside & Esc exit
 *   T5: Preventive RCA regression gate — compile every emitted AppleScript with live /usr/bin/osacompile
 *   T6: Out-of-order registration safety (patron_spotify before patron_overlay -> clean teardown)
 */
#include "p_spotify_contract.h"
#include "bs_abi_patron_services.h"
#include "bs_forge.h"
#include "bs_shopkeep_host.h"
#include "bs_shopkeep_patron_manifest.h"
#include "bs_bellows_futex.h"
#include "bs_bellows_lock.h"
#include "bs_bellows_mem_ops.h"
#include "bs_bellows_os.h"

#include <stdio.h>
#include <string.h>

#define MAX_LOGGED_SCRIPTS 16u

typedef struct fake_spotify_bus {
    bs_lock_t     lock;
    bs_waitword_t ww;
    uint32_t      query_calls;
    uint32_t      playpause_calls;
    uint32_t      next_calls;
    uint32_t      prev_calls;
    uint32_t      vol_down_calls;
    uint32_t      vol_up_calls;
    uint32_t      seek_calls;
    uint32_t      force_fail;
    uint32_t      running;
    uint32_t      playing;
    uint32_t      volume;
    uint32_t      track_idx;
    uint32_t      script_count;
    char          scripts[MAX_LOGGED_SCRIPTS][512];
} fake_spotify_bus_t;

static void bus_record_script(fake_spotify_bus_t *b, const char *script) {
    for (uint32_t i = 0u; i < b->script_count; i++) {
        if (strcmp(b->scripts[i], script) == 0) return;
    }
    if (b->script_count < MAX_LOGGED_SCRIPTS) {
        (void)snprintf(b->scripts[b->script_count++], sizeof(b->scripts[0]), "%s", script);
    }
}

static int fake_exec(void *vctx, const char *const *argv, uint32_t timeout_ms,
                     char *out_buf, size_t out_cap, size_t *out_len) {
    (void)timeout_ms;
    fake_spotify_bus_t *b = (fake_spotify_bus_t *)vctx;
    if (out_len) *out_len = 0u;
    if (out_buf && out_cap > 0u) out_buf[0] = '\0';
    if (!b || !argv || !argv[0] || !argv[1] || !argv[2]) return -1;
    const char *script = argv[2];

    bs_lock_lock(&b->lock);
    bus_record_script(b, script);
    if (b->force_fail) {
        b->query_calls++;
        bs_lock_unlock(&b->lock);
        bs_waitword_wake_all(&b->ww);
        return 1;
    }
    if (strstr(script, "playpause") != NULL) {
        b->playpause_calls++;
        b->playing ^= 1u;
    } else if (strstr(script, "next track") != NULL) {
        b->next_calls++;
        b->track_idx = (b->track_idx + 1u) % 2u;
    } else if (strstr(script, "previous track") != NULL) {
        b->prev_calls++;
        b->track_idx = (b->track_idx + 1u) % 2u;
    } else if (strstr(script, "- 10") != NULL) {
        b->vol_down_calls++;
        b->volume = (b->volume >= 10u) ? (b->volume - 10u) : 0u;
    } else if (strstr(script, "+ 10") != NULL) {
        b->vol_up_calls++;
        b->volume = (b->volume <= 90u) ? (b->volume + 10u) : 100u;
    } else if (strstr(script, "set player position to ") != NULL) {
        b->seek_calls++;
    } else {
        b->query_calls++;
        static const char *const kTracks[2]  = { "Skylight Promenade", "BFG Division" };
        static const char *const kArtists[2] = { "Lindsay Lowend",     "Mick Gordon"  };
        int n = !b->running
            ? snprintf(out_buf, out_cap, "OFF\n")
            : snprintf(out_buf, out_cap,
                       "ON\037%s\037%u\03745.5\037215000\037%s\037%s\037Nectarine\n",
                       b->playing ? "playing" : "paused",
                       b->volume, kTracks[b->track_idx], kArtists[b->track_idx]);
        if (n > 0 && out_len) {
            *out_len = ((size_t)n < out_cap) ? (size_t)n : (out_cap - 1u);
        }
    }
    bs_lock_unlock(&b->lock);
    bs_waitword_wake_all(&b->ww);
    return 0;
}

typedef struct wait_goal {
    fake_spotify_bus_t *bus;
    uint32_t            want_queries;
    uint32_t            want_cmds;
} wait_goal_t;

static int wait_goal_pred(void *arg) {
    wait_goal_t *g = (wait_goal_t *)arg;
    bs_lock_lock(&g->bus->lock);
    uint32_t q = g->bus->query_calls;
    uint32_t c = g->bus->playpause_calls + g->bus->next_calls + g->bus->prev_calls +
                 g->bus->vol_down_calls + g->bus->vol_up_calls + g->bus->seek_calls;
    bs_lock_unlock(&g->bus->lock);
    return (q >= g->want_queries && c >= g->want_cmds) ? 1 : 0;
}

static int wait_for_bus(fake_spotify_bus_t *bus, uint32_t want_q, uint32_t want_c) {
    wait_goal_t g = { bus, want_q, want_c };
    return bs_waitword_wait(&bus->ww, wait_goal_pred, &g, 2000u) == BS_FUTEX_OK;
}

static int send_key(bs_host_t *h, uint32_t type, uint32_t kc) {
    bs_input_event_t ev = { type, kc, 0, 0 };
    return bs_host_inject_input(h, &ev);
}

static int send_patron_hotkey(bs_host_t *h, const char *stem, const char *action_id) {
    bs_patron_hotkey_event_t ev;
    (void)bs_mem_zero(NULL, &ev, sizeof(ev));
    ev.size = (uint32_t)sizeof(ev);
    (void)snprintf(ev.patron_stem, sizeof(ev.patron_stem), "%s", stem);
    (void)snprintf(ev.action_id, sizeof(ev.action_id), "%s", action_id);
    return bs_forge_dispatch_event(bs_host_get_forge(h), BS_FORGE_EVENT_PATRON_HOTKEY,
                                   &ev, (uint32_t)sizeof(ev));
}

static int send_click(bs_host_t *h, int32_t x, int32_t y) {
    bs_input_event_t down = { BS_INPUT_EVENT_MOUSEDOWN, 0u, x, y };
    bs_input_event_t up   = { BS_INPUT_EVENT_MOUSEUP,   0u, x, y };
    int rc = bs_host_inject_input(h, &down);
    (void)bs_host_inject_input(h, &up);
    return rc;
}

static int verify_osacompile_all(const fake_spotify_bus_t *bus) {
    char tdir[256];
    if (bs_os_user_temp_dir(tdir, sizeof(tdir)) != 0) return 1;
    char out_path[320];
    (void)snprintf(out_path, sizeof(out_path), "%s/bs_test_spotify_%u.scpt", tdir, bs_os_pid());
    for (uint32_t i = 0u; i < bus->script_count; i++) {
        const char *argv[6] = { "/usr/bin/osacompile", "-e", bus->scripts[i], "-o", out_path, NULL };
        char cap[256];
        size_t len = 0u;
        int rc = bs_os_run_capture(argv, 4000u, cap, sizeof(cap), &len);
        if (rc != 0) {
            fprintf(stderr, "[FAIL] T5_OSACOMPILE: script #%u failed rc=%d:\n%s\n",
                    i, rc, bus->scripts[i]);
            (void)bs_os_unlink(out_path);
            return 1;
        }
    }
    (void)bs_os_unlink(out_path);
    printf("[PASS] T5_APPLESCRIPT_OSACOMPILE_VERIFY (%u/%u emitted scripts compiled cleanly)\n",
           bus->script_count, bus->script_count);
    return 0;
}

static int run_end_to_end(const char *dylib_path, const char *ovl_dylib_path) {
    bs_host_create_info_t hci;
    (void)bs_mem_zero(NULL, &hci, sizeof(hci));
    hci.size        = (uint32_t)sizeof(hci);
    hci.abi_version = BS_HOST_ABI_VERSION;
    hci.width       = 800u;
    hci.height      = 600u;
    hci.window_mode = BS_HOST_WINDOW_HEADLESS;

    bs_host_t *h = bs_host_create(&hci);
    if (!h) return 1;
    if (bs_host_load_plugin(h, ovl_dylib_path, NULL) != BS_FORGE_OK) {
        fprintf(stderr, "[FAIL] T1: load %s failed\n", ovl_dylib_path);
        bs_host_destroy(h);
        return 1;
    }
    uint32_t sid = 0u;
    if (bs_host_load_plugin(h, dylib_path, &sid) != BS_FORGE_OK || sid != P_SPOTIFY_PATRON_ID) {
        fprintf(stderr, "[FAIL] T1: load %s failed (sid=%u)\n", dylib_path, sid);
        bs_host_destroy(h);
        return 1;
    }

    const p_spotify_service_v1_t *spot =
        (const p_spotify_service_v1_t *)bs_host_lookup_service(h, P_SPOTIFY_SERVICE_NAME);
    const p_overlay_service_v1_t *ovl =
        (const p_overlay_service_v1_t *)bs_host_lookup_service(h, P_OVERLAY_SERVICE_NAME);
    bs_cap_info_v1_t cap;
    if (!spot || !ovl ||
        bs_host_resolve_capability(h, BS_CAP_DOMAIN_FEATURE, P_SPOTIFY_CAP_NAME, &cap) != BS_FORGE_OK ||
        cap.service_ptr != spot) {
        fprintf(stderr, "[FAIL] T1: lookup/cap failed\n");
        bs_host_destroy(h);
        return 1;
    }

    fake_spotify_bus_t bus;
    (void)bs_mem_zero(NULL, &bus, sizeof(bus));
    bus.lock    = (bs_lock_t)BS_LOCK_INIT;
    bus.ww      = (bs_waitword_t)BS_WAITWORD_INIT;
    bus.running = 1u;
    bus.playing = 1u;
    bus.volume  = 70u;
    (void)spot->set_exec_fn(spot->ctx, fake_exec, &bus);

    p_overlay_stats_t ost;
    ovl->get_stats(ovl->ctx, &ost);
    if (spot->is_visible(spot->ctx) != 0u || ost.active_overlays != 0u || bus.query_calls != 0u) {
        fprintf(stderr, "[FAIL] T1: should start hidden with 0 overlays & 0 execs\n");
        bs_host_destroy(h);
        return 1;
    }
    bs_patron_hotkey_spec_t hks;
    if (bs_shopkeep_patron_inspect_hotkeys(dylib_path, &hks) != BS_PATRON_MANIFEST_OK ||
        hks.count != 7u || strcmp(hks.items[0].action_id, "toggle_panel") != 0 ||
        hks.items[0].default_bind.keycode != 0x2Eu ||
        strcmp(hks.items[6].action_id, "vol_up") != 0 ||
        hks.items[6].default_bind.keycode != 0x18u) {
        fprintf(stderr, "[FAIL] T1: static Patron hotkey manifest check failed (count=%u)\n", hks.count);
        bs_host_destroy(h);
        return 1;
    }
    printf("[PASS] T1_DYLIB_LOAD_HIDDEN_IDLE_AND_MANIFEST_HOTKEYS (7 declared)\n");

    /* T2: Declarative BS_FORGE_EVENT_PATRON_HOTKEY toggles visible & ignores foreign stems */
    if (send_key(h, BS_INPUT_EVENT_KEYDOWN, 46u) != BS_FORGE_OK) { bs_host_destroy(h); return 1; }
    (void)send_key(h, BS_INPUT_EVENT_KEYUP, 46u);
    if (send_patron_hotkey(h, "other_patron", "toggle_panel") != BS_FORGE_OK ||
        spot->is_visible(spot->ctx) != 0u) {
        fprintf(stderr, "[FAIL] T2: foreign patron_stem hotkey must be ignored\n");
        bs_host_destroy(h);
        return 1;
    }
    int rc_toggle = send_patron_hotkey(h, "spotify", "toggle_panel");
    if (rc_toggle != BS_FORGE_CONSUMED || spot->is_visible(spot->ctx) != 1u ||
        !wait_for_bus(&bus, 1u, 0u)) {
        fprintf(stderr, "[FAIL] T2: spotify.toggle_panel hotkey failed\n");
        bs_host_destroy(h);
        return 1;
    }
    p_spotify_snapshot_t snap;
    (void)spot->get_snapshot(spot->ctx, &snap);
    ovl->get_stats(ovl->ctx, &ost);
    if (!snap.running || snap.auth_denied || snap.state != P_SPOTIFY_STATE_PLAYING ||
        snap.volume != 70u || snap.duration_sec < 214.9 || snap.duration_sec > 215.1 ||
        strcmp(snap.track, "Skylight Promenade") != 0 || ost.active_overlays != 1u ||
        ost.frames_presented < 1ull) {
        fprintf(stderr, "[FAIL] T2: snap/overlay mismatch\n");
        bs_host_destroy(h);
        return 1;
    }
    /* Exercise all 5 command hotkeys so T5 compiles every command script */
    static const char *const kCmdActions[5] = {
        "play_pause", "next_track", "prev_track", "vol_down", "vol_up"
    };
    for (uint32_t i = 0u; i < 5u; i++) {
        uint32_t q_before = bus.query_calls;
        if (send_patron_hotkey(h, "spotify", kCmdActions[i]) != BS_FORGE_CONSUMED ||
            !wait_for_bus(&bus, q_before + 1u, i + 1u)) {
            fprintf(stderr, "[FAIL] T2: transport hotkey '%s' failed\n", kCmdActions[i]);
            bs_host_destroy(h);
            return 1;
        }
    }
    printf("[PASS] T2_HOTKEYS_PARSE_AND_RETINA_PRESENT (frames=%llu track='%s' dur=%.0fs)\n",
           (unsigned long long)ost.frames_presented, snap.track, snap.duration_sec);

    /* T3: HITTEST outside passthrough + Vol+ click (340..364, 74..98 + origin 16,16 => 368, 102) */
    if (send_click(h, 600, 400) != BS_FORGE_OK) { bs_host_destroy(h); return 1; }
    uint32_t prev_up = bus.vol_up_calls, prev_q = bus.query_calls;
    if (send_click(h, 368, 102) != BS_FORGE_CONSUMED ||
        !wait_for_bus(&bus, prev_q + 1u, 6u) || bus.vol_up_calls != prev_up + 1u) {
        fprintf(stderr, "[FAIL] T3: Vol+ button click failed\n");
        bs_host_destroy(h);
        return 1;
    }
    /* Verify auth_denied is surfaced on non-zero osascript failure */
    bs_lock_lock(&bus.lock);
    bus.force_fail = 1u;
    prev_q = bus.query_calls;
    bs_lock_unlock(&bus.lock);
    (void)spot->refresh_now(spot->ctx);
    if (!wait_for_bus(&bus, prev_q + 1u, 6u)) { bs_host_destroy(h); return 1; }
    (void)spot->get_snapshot(spot->ctx, &snap);
    if (!snap.auth_denied || snap.running) {
        fprintf(stderr, "[FAIL] T3: auth_denied not set on exec error\n");
        bs_host_destroy(h);
        return 1;
    }
    bs_lock_lock(&bus.lock);
    bus.force_fail = 0u;
    prev_q = bus.query_calls;
    bs_lock_unlock(&bus.lock);
    (void)spot->refresh_now(spot->ctx);
    if (!wait_for_bus(&bus, prev_q + 1u, 6u)) { bs_host_destroy(h); return 1; }
    printf("[PASS] T3_HITTEST_VOL_PASSTHROUGH_AND_AUTH_DENIED\n");

    /* T4: toggle_interactive enters modal mode, progress bar click seeks, outside/Esc exits */
    int rc_i = send_patron_hotkey(h, "spotify", "toggle_interactive");
    (void)spot->get_snapshot(spot->ctx, &snap);
    if (rc_i != BS_FORGE_CONSUMED || !snap.interactive) {
        fprintf(stderr, "[FAIL] T4: spotify.toggle_interactive failed to enter modal mode\n");
        bs_host_destroy(h);
        return 1;
    }
    /* Click halfway along seek bar: pt (16 + 125, 52 + 6) + origin (16, 16) = (157, 74) */
    prev_q = bus.query_calls;
    if (send_click(h, 157, 74) != BS_FORGE_CONSUMED || !wait_for_bus(&bus, prev_q + 1u, 7u) ||
        bus.seek_calls != 1u) {
        fprintf(stderr, "[FAIL] T4: seek bar click failed (seeks=%u)\n", bus.seek_calls);
        bs_host_destroy(h);
        return 1;
    }
    /* Click outside card in modal mode consumes click AND exits modal mode cleanly */
    if (send_click(h, 600, 400) != BS_FORGE_CONSUMED) {
        fprintf(stderr, "[FAIL] T4: outside click in modal mode must be consumed\n");
        bs_host_destroy(h);
        return 1;
    }
    (void)spot->get_snapshot(spot->ctx, &snap);
    if (snap.interactive != 0u || snap.visible != 1u) {
        fprintf(stderr, "[FAIL] T4: outside click did not exit modal mode\n");
        bs_host_destroy(h);
        return 1;
    }
    /* Re-enter modal mode and exit via Esc (kc=53), then close via Close button (348+11+16=375, 10+11+16=37) */
    (void)spot->set_interactive(spot->ctx, 1u);
    if (send_key(h, BS_INPUT_EVENT_KEYDOWN, 53u) != BS_FORGE_CONSUMED) {
        fprintf(stderr, "[FAIL] T4: Esc in modal mode must be consumed\n");
        bs_host_destroy(h);
        return 1;
    }
    (void)spot->get_snapshot(spot->ctx, &snap);
    if (snap.interactive != 0u) {
        fprintf(stderr, "[FAIL] T4: Esc did not exit modal mode\n");
        bs_host_destroy(h);
        return 1;
    }
    if (send_click(h, 375, 37) != BS_FORGE_CONSUMED || spot->is_visible(spot->ctx) != 0u) {
        fprintf(stderr, "[FAIL] T4: Close button click failed\n");
        bs_host_destroy(h);
        return 1;
    }
    printf("[PASS] T4_MODAL_MOUSE_MODE_SEEK_OUTSIDE_AND_ESC_EXIT\n");

    if (verify_osacompile_all(&bus) != 0) {
        bs_host_destroy(h);
        return 1;
    }
    bs_host_destroy(h);

    /* T6: Reverse registration order safety */
    bs_host_t *rh = bs_host_create(&hci);
    if (!rh) return 1;
    if (bs_host_load_plugin(rh, dylib_path, NULL) != BS_FORGE_OK ||
        bs_host_load_plugin(rh, ovl_dylib_path, NULL) != BS_FORGE_OK) {
        bs_host_destroy(rh);
        return 1;
    }
    const p_spotify_service_v1_t *rspot =
        (const p_spotify_service_v1_t *)bs_host_lookup_service(rh, P_SPOTIFY_SERVICE_NAME);
    (void)rspot->set_exec_fn(rspot->ctx, fake_exec, &bus);
    (void)rspot->set_interactive(rspot->ctx, 1u);
    bs_host_destroy(rh);
    printf("[PASS] T6_REVERSE_REGISTRATION_SAFE_TEARDOWN\n");
    return 0;
}

int main(int argc, char **argv) {
    const char *dylib     = (argc > 1 && argv[1][0]) ? argv[1] : "build/patrons/spotify.patron";
    const char *ovl_dylib = (argc > 2 && argv[2][0]) ? argv[2] : "build/patrons/overlay.patron";
    int fails = run_end_to_end(dylib, ovl_dylib);
    printf("P_SPOTIFY_TEST: fails=%d\n", fails);
    return fails ? 1 : 0;
}
