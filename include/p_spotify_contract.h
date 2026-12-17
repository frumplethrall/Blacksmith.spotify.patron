/*
 * Blacksmith/patrons/patron_spotify/include/p_spotify_contract.h
 * Sealed Pure-C23 Public ABI for Spotify Mini-Player Overlay Patron ("spotify.v1", ID 95).
 *
 * Renders a 2x HiDPI Retina corner music player via "overlay.v1" (CPU BGRA8),
 * controls the local macOS Spotify desktop app via Bellows subprocess capture on a
 * background worker thread, and supports non-blocking HUD mode + modal mouse-interact mode.
 *
 * ZERO Metal, Objective-C, AppKit, CoreFoundation, Vulkan, Win32, or Wine headers.
 * ZERO static inline functions; ZERO mutable globals.
 */
#ifndef P_SPOTIFY_CONTRACT_H
#define P_SPOTIFY_CONTRACT_H

#include "bs_forge_services_contract.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_SPOTIFY_PATRON_ID    95u
#define P_SPOTIFY_SERVICE_NAME "spotify.v1"
#define P_SPOTIFY_CAP_NAME     "feature.music_overlay"
#define P_SPOTIFY_ABI_V1       1u

enum p_spotify_status {
    P_SPOTIFY_OK          =  0,
    P_SPOTIFY_ERR_INVALID = -70,
    P_SPOTIFY_ERR_STATE   = -71,
    P_SPOTIFY_ERR_NOMEM   = -72,
    P_SPOTIFY_ERR_NOENT   = -73,
};

enum p_spotify_state {
    P_SPOTIFY_STATE_STOPPED = 0u,
    P_SPOTIFY_STATE_PLAYING = 1u,
    P_SPOTIFY_STATE_PAUSED  = 2u,
};

enum p_spotify_cmd {
    P_SPOTIFY_CMD_PLAYPAUSE = 1u,
    P_SPOTIFY_CMD_NEXT      = 2u,
    P_SPOTIFY_CMD_PREV      = 3u,
    P_SPOTIFY_CMD_VOL_DOWN  = 4u,
    P_SPOTIFY_CMD_VOL_UP    = 5u,
};

typedef int (*p_spotify_exec_fn_t)(void *exec_ctx, const char *const *argv, uint32_t timeout_ms,
                                   char *out_buf, size_t out_cap, size_t *out_len);

typedef struct p_spotify_snapshot {
    uint32_t running;
    uint32_t state;       /* enum p_spotify_state */
    uint32_t volume;      /* 0..100 */
    uint32_t visible;     /* 0 = hidden, 1 = visible on overlay */
    uint32_t interactive; /* 0 = passive HUD, 1 = modal cursor interaction */
    uint32_t auth_denied; /* 1 if macOS Automation/osascript returned an error */
    double   position_sec;
    double   duration_sec;
    char     track[128];
    char     artist[128];
    char     album[128];
} p_spotify_snapshot_t;

typedef struct p_spotify_service_v1 {
    uint32_t size;
    uint32_t abi_version; /* P_SPOTIFY_ABI_V1 */
    void    *ctx;

    int      (*set_visible)(void *ctx, uint32_t visible);
    uint32_t (*is_visible)(const void *ctx);
    int      (*set_interactive)(void *ctx, uint32_t interactive);
    int      (*send_cmd)(void *ctx, uint32_t cmd);
    int      (*seek)(void *ctx, double pos_sec);
    int      (*refresh_now)(void *ctx);
    int      (*get_snapshot)(const void *ctx, p_spotify_snapshot_t *out);
    int      (*set_exec_fn)(void *ctx, p_spotify_exec_fn_t fn, void *exec_ctx);
} p_spotify_service_v1_t;

/* Tier-1 Forge Patron entry point. */
const bs_forge_services_contract_v1_t *p_spotify_get_contract_v1(void);

#ifdef __cplusplus
}
#endif

#endif /* P_SPOTIFY_CONTRACT_H */
