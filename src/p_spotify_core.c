/*
 * Blacksmith/patrons/patron_spotify/src/p_spotify_core.c
 * Tier-1 Forge Patron "spotify.v1" (ID 95): 2x Retina Spotify overlay mini-player.
 *
 * - Lazily resolves "overlay.v1" via svc->lookup_service() (zero _p_overlay_* symbols).
 * - Starts hidden with zero idle subprocesses; Ctrl+Option+M toggles visibility,
 *   Ctrl+Option+I toggles interactive mouse mode (P_OVL_INPUT_MODAL, revealing cursor;
 *   clicking outside the card or pressing Esc snaps back to FPS capture cleanly).
 * - Runs all Spotify.app queries/commands/seeks on a Bellows worker thread via bs_waitword_t.
 * - ZERO Apple frameworks, ZERO mutable globals, 100% bs_mem_host_* and Nibbler logging.
 */
#include "p_spotify_contract.h"
#include "p_spotify_backend.h"
#include "p_spotify_ui.h"
#include "bs_abi_patron_services.h"
#include "bs_forge_runtime_contract.h"
#include "bs_bellows_futex.h"
#include "bs_bellows_lock.h"
#include "bs_bellows_mem_ops.h"
#include "bs_bellows_os.h"
#include "bs_nibbler.h"

#include <string.h>

#define P_SPOTIFY_KC_CTRL   59u
#define P_SPOTIFY_KC_OPT    58u
#define P_SPOTIFY_KC_ESC    53u
#define P_SPOTIFY_KC_M      46u
#define P_SPOTIFY_KC_I      34u
#define P_SPOTIFY_KC_SPACE  49u
#define P_SPOTIFY_KC_LEFT   123u
#define P_SPOTIFY_KC_RIGHT  124u
#define P_SPOTIFY_KC_MINUS  27u
#define P_SPOTIFY_KC_EQUAL  24u
#define P_SPOTIFY_POLL_MS   1000u

typedef struct p_spotify_ctx {
    bs_forge_services_v1_t        svc;
    bs_nibbler_t                 *nibbler;
    const p_overlay_service_v1_t *ovl;
    uint32_t                      overlay_id;
    float                         card_x;
    float                         card_y;

    bs_lock_t                     lock;
    bs_waitword_t                 ww;
    bs_os_thread_t               *worker;
    uint32_t                      stopping;
    uint32_t                      visible;
    uint32_t                      interactive;
    uint32_t                      refresh_req;
    uint32_t                      pending_cmd;
    uint32_t                      pending_seek;
    double                        pending_seek_sec;
    uint32_t                      hover_act;
    uint32_t                      mod_mask; /* bit 0 = Ctrl, bit 1 = Option */

    p_spotify_exec_fn_t           exec_fn;
    void                         *exec_ctx;
    p_spotify_snapshot_t          snap;
    p_spotify_service_v1_t        service;
} p_spotify_ctx_t;

static const p_overlay_service_v1_t *spotify_lookup_overlay(const p_spotify_ctx_t *c) {
    if (!c || !c->svc.lookup_service) return NULL;
    const p_overlay_service_v1_t *ovl =
        (const p_overlay_service_v1_t *)c->svc.lookup_service(c->svc.host_ctx,
                                                              P_OVERLAY_SERVICE_NAME);
    if (!ovl || ovl->abi_version != P_OVERLAY_ABI_V1 ||
        ovl->size < (uint32_t)sizeof(p_overlay_service_v1_t)) {
        return NULL;
    }
    return ovl;
}

static void spotify_place_card(p_spotify_ctx_t *c, const p_overlay_service_v1_t *ovl,
                               uint32_t oid) {
    if (!c || !ovl || oid == 0u) return;
    p_overlay_viewport_t vp;
    (void)bs_mem_zero(NULL, &vp, sizeof(vp));
    if (ovl->get_viewport) ovl->get_viewport(ovl->ctx, &vp);
    float w = P_SPOTIFY_UI_PT_W;
    float h = P_SPOTIFY_UI_PT_H;
    float x = (vp.pic_w > (w + 2.0f * P_SPOTIFY_UI_MARGIN))
                  ? (vp.pic_w - w - P_SPOTIFY_UI_MARGIN)
                  : P_SPOTIFY_UI_MARGIN;
    float y = P_SPOTIFY_UI_MARGIN;
    bs_lock_lock(&c->lock);
    c->card_x = x;
    c->card_y = y;
    bs_lock_unlock(&c->lock);
    if (ovl->set_custom_rect) (void)ovl->set_custom_rect(ovl->ctx, oid, x, y, w, h);
    p_ovl_rect_t hit = { x, y, w, h };
    if (ovl->set_hit_rects) (void)ovl->set_hit_rects(ovl->ctx, oid, &hit, 1u);
}

static void spotify_paint_locked_snap(p_spotify_ctx_t *c) {
    bs_lock_lock(&c->lock);
    const p_overlay_service_v1_t *ovl = c->ovl;
    uint32_t oid = c->overlay_id;
    uint32_t vis = c->visible;
    uint32_t hov = c->hover_act;
    p_spotify_snapshot_t snap;
    (void)bs_mem_copy(NULL, &snap, sizeof(snap), &c->snap, sizeof(c->snap));
    snap.visible     = vis;
    snap.interactive = c->interactive;
    bs_lock_unlock(&c->lock);
    if (!ovl || oid == 0u || !vis || !ovl->lock_cpu_frame || !ovl->present_cpu_frame) return;

    p_overlay_frame_map_t map;
    if (ovl->lock_cpu_frame(ovl->ctx, oid, &map) != P_OVL_OK) return;
    p_spotify_ui_render(map.pixels, map.width, map.height, map.pitch, &snap, hov);
    (void)ovl->present_cpu_frame(ovl->ctx, oid);
}

static void spotify_queue_cmd(p_spotify_ctx_t *c, uint32_t cmd) {
    bs_lock_lock(&c->lock);
    c->pending_cmd = cmd;
    c->refresh_req = 1u;
    bs_lock_unlock(&c->lock);
    bs_waitword_wake_one(&c->ww);
}

static void spotify_queue_seek(p_spotify_ctx_t *c, double pos_sec) {
    if (pos_sec < 0.0) pos_sec = 0.0;
    bs_lock_lock(&c->lock);
    c->pending_seek     = 1u;
    c->pending_seek_sec = pos_sec;
    c->snap.position_sec = pos_sec;
    c->refresh_req      = 1u;
    bs_lock_unlock(&c->lock);
    spotify_paint_locked_snap(c);
    bs_waitword_wake_one(&c->ww);
}

static int spotify_set_visible_impl(p_spotify_ctx_t *c, uint32_t visible);
static int spotify_set_interactive_impl(p_spotify_ctx_t *c, uint32_t interactive);
static int spotify_handle_key(p_spotify_ctx_t *c, const bs_input_event_t *ev);

static void spotify_on_overlay_input(void *user_ctx, uint32_t overlay_id,
                                     const p_overlay_input_t *ev) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)user_ctx;
    if (!c || !ev || ev->kind != P_OVL_INP_HOST) return;
    if (ev->input.event_type == BS_INPUT_EVENT_KEYDOWN ||
        ev->input.event_type == BS_INPUT_EVENT_KEYUP) {
        if (ev->input.event_type == BS_INPUT_EVENT_KEYDOWN && ev->input.code == P_SPOTIFY_KC_ESC) {
            (void)spotify_set_interactive_impl(c, 0u);
            return;
        }
        (void)spotify_handle_key(c, &ev->input);
        return;
    }

    bs_lock_lock(&c->lock);
    if (overlay_id != c->overlay_id || !c->visible) {
        bs_lock_unlock(&c->lock);
        return;
    }
    float lx = ev->pic_x - c->card_x;
    float ly = ev->pic_y - c->card_y;
    int in_card = (lx >= 0.0f && ly >= 0.0f && lx < P_SPOTIFY_UI_PT_W && ly < P_SPOTIFY_UI_PT_H);
    double seek_frac = 0.0;
    uint32_t act = in_card ? p_spotify_ui_hit_test(lx, ly, &seek_frac) : P_SPOTIFY_ACT_NONE;
    uint32_t prev_hov = c->hover_act;
    uint32_t is_inter = c->interactive;
    double dur = c->snap.duration_sec;
    c->hover_act = act;
    bs_lock_unlock(&c->lock);

    if (ev->input.event_type == BS_INPUT_EVENT_MOUSEMOVE) {
        if (act != prev_hov) spotify_paint_locked_snap(c);
        return;
    }
    if (ev->input.event_type != BS_INPUT_EVENT_MOUSEDOWN || (ev->input.code & 0xFFu) != 0u) return;
    if (!in_card) {
        if (is_inter) (void)spotify_set_interactive_impl(c, 0u);
        return;
    }
    if (act == P_SPOTIFY_ACT_CLOSE) {
        (void)spotify_set_visible_impl(c, 0u);
    } else if (act == P_SPOTIFY_ACT_SEEK && dur > 0.0) {
        spotify_queue_seek(c, seek_frac * dur);
    } else if (act >= P_SPOTIFY_ACT_PREV && act <= P_SPOTIFY_ACT_VOL_UP) {
        static const uint32_t kActToCmd[6] = {
            0u, P_SPOTIFY_CMD_PREV, P_SPOTIFY_CMD_PLAYPAUSE,
            P_SPOTIFY_CMD_NEXT, P_SPOTIFY_CMD_VOL_DOWN, P_SPOTIFY_CMD_VOL_UP,
        };
        spotify_queue_cmd(c, kActToCmd[act]);
    }
}

static int spotify_ensure_overlay(p_spotify_ctx_t *c) {
    bs_lock_lock(&c->lock);
    if (c->overlay_id != 0u && c->ovl) {
        bs_lock_unlock(&c->lock);
        return P_SPOTIFY_OK;
    }
    bs_lock_unlock(&c->lock);

    const p_overlay_service_v1_t *ovl = spotify_lookup_overlay(c);
    if (!ovl || !ovl->create_overlay) return P_SPOTIFY_ERR_NOENT;

    p_overlay_create_desc_t d;
    (void)bs_mem_zero(NULL, &d, sizeof(d));
    d.size         = (uint32_t)sizeof(d);
    d.surface_kind = P_OVL_SURFACE_CPU_BGRA;
    d.anchor       = BS_OVERLAY_ANCHOR_CUSTOM_RECT;
    d.z_order      = 110;
    d.width        = P_SPOTIFY_UI_PX_W;
    d.height       = P_SPOTIFY_UI_PX_H;
    d.input_mode   = P_OVL_INPUT_HITTEST;
    d.opacity      = 0.96f;
    d.name         = "patron_spotify_player";

    uint32_t oid = 0u;
    int rc = ovl->create_overlay(ovl->ctx, &d, spotify_on_overlay_input, c, &oid);
    if (rc != P_OVL_OK || oid == 0u) {
        bs_nibbler_fault(c->nibbler, "patron.spotify", BS_NIB_LEVEL_WARN,
                         "overlay_create_fail", __func__, (uint32_t)rc, 0u,
                         BS_NIB_FMT_I32, "rc", (uint32_t)rc);
        return P_SPOTIFY_ERR_STATE;
    }
    bs_lock_lock(&c->lock);
    c->ovl        = ovl;
    c->overlay_id = oid;
    bs_lock_unlock(&c->lock);
    spotify_place_card(c, ovl, oid);
    return P_SPOTIFY_OK;
}

static int spotify_set_interactive_impl(p_spotify_ctx_t *c, uint32_t interactive) {
    if (!c) return P_SPOTIFY_ERR_INVALID;
    uint32_t inter = interactive ? 1u : 0u;
    if (inter) (void)spotify_set_visible_impl(c, 1u);

    bs_lock_lock(&c->lock);
    c->interactive      = inter;
    c->snap.interactive = inter;
    if (!inter) c->hover_act = P_SPOTIFY_ACT_NONE;
    const p_overlay_service_v1_t *ovl = c->ovl;
    uint32_t oid = c->overlay_id;
    uint32_t vis = c->visible;
    bs_lock_unlock(&c->lock);

    if (ovl && oid != 0u && ovl->set_input_mode) {
        uint32_t mode = inter ? P_OVL_INPUT_MODAL : P_OVL_INPUT_HITTEST;
        (void)ovl->set_input_mode(ovl->ctx, oid, mode);
    }
    if (vis) spotify_paint_locked_snap(c);
    return P_SPOTIFY_OK;
}

static int spotify_set_visible_impl(p_spotify_ctx_t *c, uint32_t visible) {
    if (!c) return P_SPOTIFY_ERR_INVALID;
    uint32_t vis = visible ? 1u : 0u;
    if (vis) (void)spotify_ensure_overlay(c);

    bs_lock_lock(&c->lock);
    c->visible      = vis;
    c->snap.visible = vis;
    if (!vis) {
        c->interactive      = 0u;
        c->snap.interactive = 0u;
    }
    c->hover_act = P_SPOTIFY_ACT_NONE;
    if (vis) c->refresh_req = 1u;
    const p_overlay_service_v1_t *ovl = c->ovl;
    uint32_t oid = c->overlay_id;
    bs_lock_unlock(&c->lock);

    if (ovl && oid != 0u) {
        if (!vis && ovl->set_input_mode) {
            (void)ovl->set_input_mode(ovl->ctx, oid, P_OVL_INPUT_HITTEST);
        }
        if (ovl->set_visible) (void)ovl->set_visible(ovl->ctx, oid, vis);
    }
    if (vis) {
        spotify_paint_locked_snap(c);
        bs_waitword_wake_one(&c->ww);
    }
    return P_SPOTIFY_OK;
}

static int spotify_worker_has_work(void *arg) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)arg;
    bs_lock_lock(&c->lock);
    int ready = (c->stopping || c->pending_cmd != 0u ||
                 c->pending_seek != 0u || c->refresh_req != 0u) ? 1 : 0;
    bs_lock_unlock(&c->lock);
    return ready;
}

static void spotify_worker_main(void *arg) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)arg;
    bs_os_thread_set_qos(BS_OS_QOS_UTILITY, 0);
    for (;;) {
        bs_lock_lock(&c->lock);
        uint32_t wait_ms = (c->visible != 0u) ? P_SPOTIFY_POLL_MS : BS_FUTEX_INFINITE;
        bs_lock_unlock(&c->lock);

        (void)bs_waitword_wait(&c->ww, spotify_worker_has_work, c, wait_ms);

        bs_lock_lock(&c->lock);
        if (c->stopping) {
            bs_lock_unlock(&c->lock);
            break;
        }
        uint32_t cmd = c->pending_cmd;
        c->pending_cmd = 0u;
        uint32_t do_seek = c->pending_seek;
        double seek_sec  = c->pending_seek_sec;
        c->pending_seek  = 0u;
        uint32_t do_query = (c->visible != 0u || c->refresh_req != 0u) ? 1u : 0u;
        c->refresh_req = 0u;
        p_spotify_exec_fn_t fn = c->exec_fn;
        void *fctx = c->exec_ctx;
        bs_lock_unlock(&c->lock);

        if (cmd != 0u) (void)p_spotify_backend_send_cmd(fn, fctx, cmd);
        if (do_seek)   (void)p_spotify_backend_seek(fn, fctx, seek_sec);
        if (do_query) {
            p_spotify_snapshot_t snap;
            (void)bs_mem_zero(NULL, &snap, sizeof(snap));
            (void)p_spotify_backend_query(fn, fctx, &snap);
            bs_lock_lock(&c->lock);
            snap.visible     = c->visible;
            snap.interactive = c->interactive;
            (void)bs_mem_copy(NULL, &c->snap, sizeof(c->snap), &snap, sizeof(snap));
            bs_lock_unlock(&c->lock);
            spotify_paint_locked_snap(c);
        }
    }
}

/* ---- Published "spotify.v1" Service Methods ---- */

static int svc_set_visible(void *vctx, uint32_t visible) {
    return spotify_set_visible_impl((p_spotify_ctx_t *)vctx, visible);
}

static uint32_t svc_is_visible(const void *vctx) {
    const p_spotify_ctx_t *c = (const p_spotify_ctx_t *)vctx;
    if (!c) return 0u;
    p_spotify_ctx_t *mc = (p_spotify_ctx_t *)c;
    bs_lock_lock(&mc->lock);
    uint32_t v = mc->visible;
    bs_lock_unlock(&mc->lock);
    return v;
}

static int svc_set_interactive(void *vctx, uint32_t interactive) {
    return spotify_set_interactive_impl((p_spotify_ctx_t *)vctx, interactive);
}

static int svc_send_cmd(void *vctx, uint32_t cmd) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)vctx;
    if (!c || cmd < P_SPOTIFY_CMD_PLAYPAUSE || cmd > P_SPOTIFY_CMD_VOL_UP) {
        return P_SPOTIFY_ERR_INVALID;
    }
    spotify_queue_cmd(c, cmd);
    return P_SPOTIFY_OK;
}

static int svc_seek(void *vctx, double pos_sec) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)vctx;
    if (!c || pos_sec < 0.0) return P_SPOTIFY_ERR_INVALID;
    spotify_queue_seek(c, pos_sec);
    return P_SPOTIFY_OK;
}

static int svc_refresh_now(void *vctx) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)vctx;
    if (!c) return P_SPOTIFY_ERR_INVALID;
    bs_lock_lock(&c->lock);
    c->refresh_req = 1u;
    bs_lock_unlock(&c->lock);
    bs_waitword_wake_one(&c->ww);
    return P_SPOTIFY_OK;
}

static int svc_get_snapshot(const void *vctx, p_spotify_snapshot_t *out) {
    const p_spotify_ctx_t *c = (const p_spotify_ctx_t *)vctx;
    if (!c || !out) return P_SPOTIFY_ERR_INVALID;
    p_spotify_ctx_t *mc = (p_spotify_ctx_t *)c;
    bs_lock_lock(&mc->lock);
    (void)bs_mem_copy(NULL, out, sizeof(*out), &mc->snap, sizeof(mc->snap));
    bs_lock_unlock(&mc->lock);
    return P_SPOTIFY_OK;
}

static int svc_set_exec_fn(void *vctx, p_spotify_exec_fn_t fn, void *exec_ctx) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)vctx;
    if (!c) return P_SPOTIFY_ERR_INVALID;
    bs_lock_lock(&c->lock);
    c->exec_fn  = fn;
    c->exec_ctx = exec_ctx;
    bs_lock_unlock(&c->lock);
    return P_SPOTIFY_OK;
}

/* ---- Hotkey Dispatch (BS_FORGE_PRIO_OVERLAY) ---- */

static int spotify_handle_key(p_spotify_ctx_t *c, const bs_input_event_t *ev) {
    uint32_t kc = ev->code;
    int is_down = (ev->event_type == BS_INPUT_EVENT_KEYDOWN) ? 1 : 0;
    if (kc == P_SPOTIFY_KC_CTRL || kc == P_SPOTIFY_KC_OPT) {
        uint32_t bit = (kc == P_SPOTIFY_KC_CTRL) ? 1u : 2u;
        bs_lock_lock(&c->lock);
        if (is_down) c->mod_mask |= bit;
        else         c->mod_mask &= ~bit;
        bs_lock_unlock(&c->lock);
        return BS_FORGE_OK;
    }
    if (!is_down || ev->x != 0) return BS_FORGE_OK;

    bs_lock_lock(&c->lock);
    uint32_t mods  = c->mod_mask;
    uint32_t vis   = c->visible;
    uint32_t inter = c->interactive;
    bs_lock_unlock(&c->lock);
    if ((mods & 3u) != 3u) return BS_FORGE_OK;

    if (kc == P_SPOTIFY_KC_M) {
        (void)spotify_set_visible_impl(c, vis ? 0u : 1u);
        return BS_FORGE_CONSUMED;
    }
    if (kc == P_SPOTIFY_KC_I) {
        (void)spotify_set_interactive_impl(c, inter ? 0u : 1u);
        return BS_FORGE_CONSUMED;
    }
    static const struct { uint32_t kc; uint32_t cmd; } kHotkeys[5] = {
        { P_SPOTIFY_KC_SPACE, P_SPOTIFY_CMD_PLAYPAUSE },
        { P_SPOTIFY_KC_RIGHT, P_SPOTIFY_CMD_NEXT      },
        { P_SPOTIFY_KC_LEFT,  P_SPOTIFY_CMD_PREV      },
        { P_SPOTIFY_KC_MINUS, P_SPOTIFY_CMD_VOL_DOWN  },
        { P_SPOTIFY_KC_EQUAL, P_SPOTIFY_CMD_VOL_UP    },
    };
    for (uint32_t i = 0u; i < 5u; i++) {
        if (kc == kHotkeys[i].kc) {
            spotify_queue_cmd(c, kHotkeys[i].cmd);
            return BS_FORGE_CONSUMED;
        }
    }
    return BS_FORGE_OK;
}

static int spotify_subsys_on_event(void *vctx, uint32_t kind, const void *body, uint32_t len) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)vctx;
    if (!c || !body) return BS_FORGE_OK;
    if (kind == BS_FORGE_EVENT_INPUT && len >= (uint32_t)sizeof(bs_input_event_t)) {
        const bs_input_event_t *ie = (const bs_input_event_t *)body;
        if (ie->event_type == BS_INPUT_EVENT_KEYDOWN || ie->event_type == BS_INPUT_EVENT_KEYUP) {
            return spotify_handle_key(c, ie);
        }
        return BS_FORGE_OK;
    }
    if (kind == BS_FORGE_EVENT_WINDOW && len >= (uint32_t)sizeof(bs_window_event_t)) {
        const bs_window_event_t *we = (const bs_window_event_t *)body;
        if (we->event_type == BS_WINDOW_EVENT_RESIZE) {
            bs_lock_lock(&c->lock);
            const p_overlay_service_v1_t *ovl = c->ovl;
            uint32_t oid = c->overlay_id;
            bs_lock_unlock(&c->lock);
            if (ovl && oid != 0u) spotify_place_card(c, ovl, oid);
        }
    }
    return BS_FORGE_OK;
}

static void spotify_subsys_shutdown(void *vctx) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)vctx;
    if (!c) return;
    bs_lock_lock(&c->lock);
    c->stopping = 1u;
    bs_os_thread_t *th = c->worker;
    c->worker = NULL;
    bs_lock_unlock(&c->lock);
    bs_waitword_wake_all(&c->ww);
    if (th) bs_os_thread_join(th);

    if (c->overlay_id != 0u && c->ovl && spotify_lookup_overlay(c) == c->ovl &&
        c->ovl->destroy_overlay) {
        c->ovl->destroy_overlay(c->ovl->ctx, c->overlay_id);
    }
    c->overlay_id = 0u;
    c->ovl        = NULL;
    bs_mem_host_free(NULL, c);
}

static int spotify_subsys_init(const bs_forge_services_v1_t *svc, void **out_ctx) {
    if (!svc || !out_ctx) return BS_FORGE_ERR_INVALID;
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)bs_mem_host_calloc(NULL, 1u, sizeof(*c));
    if (!c) return BS_FORGE_ERR_NOMEM;
    size_t csz = (svc->size < (uint32_t)sizeof(c->svc)) ? (size_t)svc->size : sizeof(c->svc);
    (void)bs_mem_copy(NULL, &c->svc, sizeof(c->svc), svc, csz);
    c->nibbler = bs_forge_lookup_nibbler_v1(svc);
    c->lock    = (bs_lock_t)BS_LOCK_INIT;
    c->ww      = (bs_waitword_t)BS_WAITWORD_INIT;

    c->service.size            = (uint32_t)sizeof(c->service);
    c->service.abi_version     = P_SPOTIFY_ABI_V1;
    c->service.ctx             = c;
    c->service.set_visible     = svc_set_visible;
    c->service.is_visible      = svc_is_visible;
    c->service.set_interactive = svc_set_interactive;
    c->service.send_cmd        = svc_send_cmd;
    c->service.seek            = svc_seek;
    c->service.refresh_now     = svc_refresh_now;
    c->service.get_snapshot    = svc_get_snapshot;
    c->service.set_exec_fn     = svc_set_exec_fn;

    c->worker = bs_os_thread_spawn(spotify_worker_main, c);
    if (!c->worker) {
        bs_mem_host_free(NULL, c);
        return BS_FORGE_ERR_NOMEM;
    }
    if (svc->size >= (uint32_t)sizeof(bs_forge_services_v1_t) && svc->register_capability) {
        bs_cap_desc_v1_t cap = {
            (uint32_t)sizeof(bs_cap_desc_v1_t), BS_CAP_DOMAIN_FEATURE,
            P_SPOTIFY_CAP_NAME, "spotify.overlay.1.0", BS_CAP_VERSION(1u, 0u, 0u),
            BS_CAP_PRIO_BUILTIN, P_SPOTIFY_ABI_V1, 0u, &c->service
        };
        (void)svc->register_capability(svc->host_ctx, svc->self_service_id, &cap);
    }
    *out_ctx = c;
    return BS_FORGE_OK;
}

static void *spotify_subsys_query_service(void *vctx, const char *service_name) {
    p_spotify_ctx_t *c = (p_spotify_ctx_t *)vctx;
    if (!c || !service_name) return NULL;
    return (strcmp(service_name, P_SPOTIFY_SERVICE_NAME) == 0) ? &c->service : NULL;
}

static const bs_forge_services_contract_v1_t kSpotifyPatronAbi = {
    .size           = (uint32_t)sizeof(bs_forge_services_contract_v1_t),
    .abi_version    = BS_FORGE_ABI_VERSION,
    .service_id     = P_SPOTIFY_PATRON_ID,
    .name           = P_SPOTIFY_SERVICE_NAME,
    .init           = spotify_subsys_init,
    .shutdown       = spotify_subsys_shutdown,
    .on_event       = spotify_subsys_on_event,
    .on_async_job   = NULL,
    .query_service  = spotify_subsys_query_service,
    .event_priority = BS_FORGE_PRIO_OVERLAY,
    .display_name   = "Spotify Overlay Mini-Player Patron",
};

const bs_forge_services_contract_v1_t *p_spotify_get_contract_v1(void) {
    return &kSpotifyPatronAbi;
}
