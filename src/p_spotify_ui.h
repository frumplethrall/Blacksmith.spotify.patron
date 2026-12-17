/*
 * Blacksmith/patrons/patron_spotify/src/p_spotify_ui.h
 * Internal pure-C23 2x HiDPI Retina BGRA8 mini-player renderer and single-source hit layout.
 */
#ifndef P_SPOTIFY_UI_H
#define P_SPOTIFY_UI_H

#include "p_spotify_contract.h"
#include "bs_abi_patron_services.h"

#include <stdint.h>

/* 2x Retina pixel backing mapped cleanly into 380x112 logical display points. */
#define P_SPOTIFY_UI_SCALE  2u
#define P_SPOTIFY_UI_PT_W   380.0f
#define P_SPOTIFY_UI_PT_H   112.0f
#define P_SPOTIFY_UI_PX_W   760u
#define P_SPOTIFY_UI_PX_H   224u
#define P_SPOTIFY_UI_MARGIN 16.0f

enum p_spotify_ui_act {
    P_SPOTIFY_ACT_NONE      = 0u,
    P_SPOTIFY_ACT_PREV      = 1u,
    P_SPOTIFY_ACT_PLAYPAUSE = 2u,
    P_SPOTIFY_ACT_NEXT      = 3u,
    P_SPOTIFY_ACT_VOL_DOWN  = 4u,
    P_SPOTIFY_ACT_VOL_UP    = 5u,
    P_SPOTIFY_ACT_CLOSE     = 6u,
    P_SPOTIFY_ACT_SEEK      = 7u,
};

/* Hit-test logical point coordinates relative to card origin; out_seek_frac valid for ACT_SEEK. */
uint32_t p_spotify_ui_hit_test(float local_pt_x, float local_pt_y, double *out_seek_frac);
void     p_spotify_ui_render(void *bgra_pixels, uint32_t width, uint32_t height, uint32_t pitch,
                             const p_spotify_snapshot_t *snap, uint32_t hover_act);

#endif /* P_SPOTIFY_UI_H */
