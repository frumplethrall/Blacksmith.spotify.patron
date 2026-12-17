/*
 * Blacksmith/patrons/patron_spotify/src/p_spotify_ui.c
 * Pure-C23 2x HiDPI Retina software BGRA8 mini-player renderer with scaled const 5x7 font
 * and single-source logical-point button + seek-bar geometry. ZERO frameworks; ZERO globals.
 */
#include "p_spotify_ui.h"

#include <stdio.h>
#include <string.h>

typedef struct ui_canvas {
    uint8_t *base;
    uint32_t w;
    uint32_t h;
    uint32_t pitch;
} ui_canvas_t;

typedef struct ui_btn_def {
    uint32_t act;
    uint32_t x; /* Logical points (scaled x2 onto 760x224 backing) */
    uint32_t y;
    uint32_t w;
    uint32_t h;
} ui_btn_def_t;

/* Single-source logical-point geometry (380x112 pt) shared by renderer & hit-tester. */
static const ui_btn_def_t kUiButtons[6] = {
    { P_SPOTIFY_ACT_PREV,      16u,  72u, 34u, 28u },
    { P_SPOTIFY_ACT_PLAYPAUSE, 58u,  68u, 42u, 34u },
    { P_SPOTIFY_ACT_NEXT,      108u, 72u, 34u, 28u },
    { P_SPOTIFY_ACT_VOL_DOWN,  228u, 74u, 24u, 24u },
    { P_SPOTIFY_ACT_VOL_UP,    340u, 74u, 24u, 24u },
    { P_SPOTIFY_ACT_CLOSE,     348u, 10u, 22u, 22u },
};

static const ui_btn_def_t kSeekBarPt = { P_SPOTIFY_ACT_SEEK, 16u, 52u, 250u, 12u };

/* Printable ASCII 0x20..0x7E 5x7 column-major bitmap font (bit 0 = top row). */
static const uint8_t kFont5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00},
    {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1C,0x22,0x41,0x00},
    {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00},
    {0x20,0x10,0x08,0x04,0x02}, {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10},
    {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00},
    {0x00,0x56,0x36,0x00,0x00}, {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, {0x32,0x49,0x79,0x41,0x3E},
    {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04},
    {0x40,0x40,0x40,0x40,0x40}, {0x00,0x01,0x02,0x04,0x00}, {0x20,0x54,0x54,0x54,0x78},
    {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20}, {0x38,0x44,0x44,0x48,0x7F},
    {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, {0x0C,0x52,0x52,0x52,0x3E},
    {0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00},
    {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00}, {0x7C,0x04,0x18,0x04,0x78},
    {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38}, {0x7C,0x14,0x14,0x14,0x08},
    {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08}, {0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C},
    {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44}, {0x0C,0x50,0x50,0x50,0x3C},
    {0x44,0x64,0x54,0x4C,0x44}, {0x00,0x08,0x36,0x41,0x00}, {0x00,0x00,0x7F,0x00,0x00},
    {0x00,0x41,0x36,0x08,0x00}, {0x08,0x04,0x08,0x10,0x08},
};

static uint32_t ui_bgra(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static void ui_fill_rect(const ui_canvas_t *cv, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                         uint32_t bgra) {
    uint32_t x1 = (x + w < cv->w) ? (x + w) : cv->w;
    uint32_t y1 = (y + h < cv->h) ? (y + h) : cv->h;
    for (uint32_t yy = y; yy < y1; yy++) {
        uint32_t *row = (uint32_t *)(cv->base + (size_t)yy * (size_t)cv->pitch);
        for (uint32_t xx = x; xx < x1; xx++) row[xx] = bgra;
    }
}

static void ui_stroke_rect(const ui_canvas_t *cv, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                           uint32_t thick, uint32_t bgra) {
    if (w < thick * 2u || h < thick * 2u) return;
    ui_fill_rect(cv, x, y, w, thick, bgra);
    ui_fill_rect(cv, x, y + h - thick, w, thick, bgra);
    ui_fill_rect(cv, x, y, thick, h, bgra);
    ui_fill_rect(cv, x + w - thick, y, thick, h, bgra);
}

static void ui_draw_glyph_scaled(const ui_canvas_t *cv, uint32_t x, uint32_t y, unsigned char ch,
                                 uint32_t scale, uint32_t bgra) {
    uint32_t idx = (ch >= 0x20u && ch <= 0x7Eu) ? (uint32_t)(ch - 0x20u) : ('?' - 0x20u);
    for (uint32_t col = 0u; col < 5u; col++) {
        uint8_t bits = kFont5x7[idx][col];
        for (uint32_t row = 0u; row < 7u; row++) {
            if ((bits & (1u << row)) != 0u) {
                ui_fill_rect(cv, x + col * scale, y + row * scale, scale, scale, bgra);
            }
        }
    }
}

static void ui_draw_text_scaled(const ui_canvas_t *cv, uint32_t x, uint32_t y, const char *text,
                                uint32_t max_chars, uint32_t scale, uint32_t bgra) {
    if (!text || max_chars == 0u || scale == 0u) return;
    uint32_t adv = 6u * scale;
    size_t len = strlen(text);
    uint32_t clip = (len > max_chars && max_chars >= 4u) ? (max_chars - 3u) : max_chars;
    uint32_t drawn = 0u;
    for (size_t i = 0u; i < len && drawn < clip; i++, drawn++) {
        ui_draw_glyph_scaled(cv, x + drawn * adv, y, (unsigned char)text[i], scale, bgra);
    }
    if (len > max_chars && max_chars >= 4u) {
        for (uint32_t k = 0u; k < 3u; k++) {
            ui_draw_glyph_scaled(cv, x + (drawn + k) * adv, y, '.', scale, bgra);
        }
    }
}

static void ui_draw_card_shell(const ui_canvas_t *cv, uint32_t green, uint32_t interactive) {
    uint32_t bg  = ui_bgra(0x14u, 0x16u, 0x1Cu, 0xEEu);
    uint32_t bdr = interactive ? green : ui_bgra(0x36u, 0x3Du, 0x4Cu, 0xFFu);
    ui_fill_rect(cv, 0u, 0u, cv->w, cv->h, bg);
    ui_stroke_rect(cv, 0u, 0u, cv->w, cv->h, interactive ? 4u : 2u, bdr);
    ui_fill_rect(cv, 2u, 2u, cv->w - 4u, 6u, green);
    /* Crisp 6px rounded corner transparency clip */
    static const uint32_t kCornerCut[6][2] = {
        {0u, 0u}, {2u, 0u}, {4u, 0u}, {0u, 2u}, {2u, 2u}, {0u, 4u},
    };
    for (uint32_t i = 0u; i < 6u; i++) {
        uint32_t cx = kCornerCut[i][0], cy = kCornerCut[i][1];
        ui_fill_rect(cv, cx, cy, 2u, 2u, 0u);
        ui_fill_rect(cv, cv->w - 2u - cx, cy, 2u, 2u, 0u);
        ui_fill_rect(cv, cx, cv->h - 2u - cy, 2u, 2u, 0u);
        ui_fill_rect(cv, cv->w - 2u - cx, cv->h - 2u - cy, 2u, 2u, 0u);
    }
}

static void ui_draw_play_icon(const ui_canvas_t *cv, uint32_t cx, uint32_t cy,
                              uint32_t playing, uint32_t fg) {
    if (playing) {
        ui_fill_rect(cv, cx - 10u, cy - 12u, 7u, 24u, fg);
        ui_fill_rect(cv, cx + 3u,  cy - 12u, 7u, 24u, fg);
        return;
    }
    for (int32_t dy = -12; dy <= 12; dy++) {
        uint32_t abs_dy = (uint32_t)(dy < 0 ? -dy : dy);
        uint32_t span = (abs_dy <= 12u) ? (15u - (abs_dy * 15u) / 13u) : 0u;
        if (span > 0u) ui_fill_rect(cv, cx - 6u, (uint32_t)((int32_t)cy + dy), span, 1u, fg);
    }
}

static void ui_draw_skip_icon(const ui_canvas_t *cv, uint32_t cx, uint32_t cy,
                              int dir, uint32_t fg) {
    if (dir < 0) {
        ui_fill_rect(cv, cx - 12u, cy - 10u, 4u, 21u, fg);
        for (int32_t dy = -10; dy <= 10; dy++) {
            uint32_t abs_dy = (uint32_t)(dy < 0 ? -dy : dy);
            uint32_t span = 12u - (abs_dy * 12u) / 11u;
            ui_fill_rect(cv, cx + 10u - span, (uint32_t)((int32_t)cy + dy), span, 1u, fg);
        }
        return;
    }
    ui_fill_rect(cv, cx + 8u, cy - 10u, 4u, 21u, fg);
    for (int32_t dy = -10; dy <= 10; dy++) {
        uint32_t abs_dy = (uint32_t)(dy < 0 ? -dy : dy);
        uint32_t span = 12u - (abs_dy * 12u) / 11u;
        ui_fill_rect(cv, cx - 10u, (uint32_t)((int32_t)cy + dy), span, 1u, fg);
    }
}

static void ui_draw_buttons(const ui_canvas_t *cv, const p_spotify_snapshot_t *snap,
                            uint32_t hover_act, uint32_t green) {
    uint32_t btn_bg   = ui_bgra(0x25u, 0x2Au, 0x36u, 0xFFu);
    uint32_t btn_hov  = ui_bgra(0x3Bu, 0x43u, 0x56u, 0xFFu);
    uint32_t fg_white = ui_bgra(0xF5u, 0xF7u, 0xFAu, 0xFFu);
    uint32_t fg_dark  = ui_bgra(0x0Eu, 0x11u, 0x16u, 0xFFu);

    for (uint32_t i = 0u; i < 6u; i++) {
        const ui_btn_def_t *b = &kUiButtons[i];
        uint32_t bx = b->x * P_SPOTIFY_UI_SCALE, by = b->y * P_SPOTIFY_UI_SCALE;
        uint32_t bw = b->w * P_SPOTIFY_UI_SCALE, bh = b->h * P_SPOTIFY_UI_SCALE;
        int is_play = (b->act == P_SPOTIFY_ACT_PLAYPAUSE);
        uint32_t fill = is_play
            ? ((hover_act == b->act) ? ui_bgra(0x2Du, 0xDFu, 0x6Cu, 0xFFu) : green)
            : ((hover_act == b->act) ? btn_hov : btn_bg);
        ui_fill_rect(cv, bx, by, bw, bh, fill);
        uint32_t cx = bx + bw / 2u, cy = by + bh / 2u;
        if (b->act == P_SPOTIFY_ACT_PREV) {
            ui_draw_skip_icon(cv, cx, cy, -1, fg_white);
        } else if (is_play) {
            ui_draw_play_icon(cv, cx, cy, snap->state == P_SPOTIFY_STATE_PLAYING, fg_dark);
        } else if (b->act == P_SPOTIFY_ACT_NEXT) {
            ui_draw_skip_icon(cv, cx, cy, 1, fg_white);
        } else if (b->act == P_SPOTIFY_ACT_VOL_DOWN) {
            ui_fill_rect(cv, cx - 8u, cy - 2u, 16u, 4u, fg_white);
        } else {
            uint32_t gly = (b->act == P_SPOTIFY_ACT_VOL_UP) ? '+' : 'X';
            ui_draw_glyph_scaled(cv, cx - 5u, cy - 7u, (unsigned char)gly, 2u, fg_white);
        }
    }
}

static void ui_draw_progress_and_vol(const ui_canvas_t *cv, const p_spotify_snapshot_t *snap,
                                     uint32_t hover_act, uint32_t green) {
    uint32_t track_bg = ui_bgra(0x2Cu, 0x31u, 0x3Fu, 0xFFu);
    uint32_t muted    = ui_bgra(0xA8u, 0xB2u, 0xC4u, 0xFFu);
    uint32_t white    = ui_bgra(0xF5u, 0xF7u, 0xFAu, 0xFFu);

    uint32_t px = kSeekBarPt.x * P_SPOTIFY_UI_SCALE;
    uint32_t py = (kSeekBarPt.y + 3u) * P_SPOTIFY_UI_SCALE;
    uint32_t pw = kSeekBarPt.w * P_SPOTIFY_UI_SCALE;
    uint32_t ph = 10u;
    ui_fill_rect(cv, px, py, pw, ph, track_bg);

    double frac = (snap->duration_sec > 0.0) ? (snap->position_sec / snap->duration_sec) : 0.0;
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    uint32_t fill_w = (uint32_t)(frac * (double)pw + 0.5);
    if (fill_w > 0u) ui_fill_rect(cv, px, py, fill_w, ph, green);
    if (hover_act == P_SPOTIFY_ACT_SEEK && snap->duration_sec > 0.0) {
        uint32_t kx = px + ((fill_w > 6u) ? (fill_w - 6u) : 0u);
        ui_fill_rect(cv, kx, py - 4u, 12u, ph + 8u, white);
    }

    uint32_t ps = (uint32_t)((snap->position_sec > 0.0) ? snap->position_sec : 0.0);
    uint32_t ds = (uint32_t)((snap->duration_sec > 0.0) ? snap->duration_sec : 0.0);
    char tbuf[24];
    (void)snprintf(tbuf, sizeof(tbuf), "%u:%02u/%u:%02u",
                   ps / 60u, ps % 60u, ds / 60u, ds % 60u);
    ui_draw_text_scaled(cv, 548u, 108u, tbuf, 11u, 2u, muted);

    /* Volume bar between Vol- (228+24=252 pt) and Vol+ (340 pt) */
    const uint32_t vx = 520u, vy = 166u, vw = 144u, vh = 10u;
    ui_fill_rect(cv, vx, vy, vw, vh, track_bg);
    uint32_t vol = (snap->volume <= 100u) ? snap->volume : 100u;
    uint32_t vw_fill = (vw * vol) / 100u;
    if (vw_fill > 0u) ui_fill_rect(cv, vx, vy, vw_fill, vh, green);
}

uint32_t p_spotify_ui_hit_test(float local_pt_x, float local_pt_y, double *out_seek_frac) {
    if (out_seek_frac) *out_seek_frac = 0.0;
    for (uint32_t i = 0u; i < 6u; i++) {
        const ui_btn_def_t *b = &kUiButtons[i];
        if (local_pt_x >= (float)b->x && local_pt_y >= (float)b->y &&
            local_pt_x < (float)(b->x + b->w) && local_pt_y < (float)(b->y + b->h)) {
            return b->act;
        }
    }
    if (local_pt_x >= (float)kSeekBarPt.x && local_pt_y >= (float)kSeekBarPt.y &&
        local_pt_x < (float)(kSeekBarPt.x + kSeekBarPt.w) &&
        local_pt_y < (float)(kSeekBarPt.y + kSeekBarPt.h)) {
        if (out_seek_frac) {
            double f = ((double)local_pt_x - (double)kSeekBarPt.x) / (double)kSeekBarPt.w;
            *out_seek_frac = (f < 0.0) ? 0.0 : ((f > 1.0) ? 1.0 : f);
        }
        return P_SPOTIFY_ACT_SEEK;
    }
    return P_SPOTIFY_ACT_NONE;
}

void p_spotify_ui_render(void *bgra_pixels, uint32_t width, uint32_t height, uint32_t pitch,
                         const p_spotify_snapshot_t *snap, uint32_t hover_act) {
    if (!bgra_pixels || !snap || width < 320u || height < 96u || pitch < width * 4u) return;
    ui_canvas_t cv = { (uint8_t *)bgra_pixels, width, height, pitch };
    uint32_t green = ui_bgra(0x1Du, 0xB9u, 0x54u, 0xFFu);
    uint32_t white = ui_bgra(0xF6u, 0xF8u, 0xFCu, 0xFFu);
    uint32_t muted = ui_bgra(0xA6u, 0xB0u, 0xC2u, 0xFFu);
    uint32_t amber = ui_bgra(0xF5u, 0xB0u, 0x41u, 0xFFu);

    ui_draw_card_shell(&cv, green, snap->interactive);

    const char *title = snap->track[0]
        ? snap->track
        : (snap->auth_denied ? "Spotify Access Blocked"
                             : (snap->running ? "Nothing Playing" : "Spotify Not Running"));
    const char *sub = snap->artist[0]
        ? snap->artist
        : (snap->auth_denied ? "Allow Automation in Privacy Settings"
                             : (snap->running ? "Start a track in Spotify"
                                              : "Open Spotify | Ctrl+Opt+I mouse"));
    ui_draw_text_scaled(&cv, 32u, 26u, title, 34u, 3u, snap->auth_denied ? amber : white);
    ui_draw_text_scaled(&cv, 32u, 64u, sub,   50u, 2u, muted);

    ui_draw_progress_and_vol(&cv, snap, hover_act, green);
    ui_draw_buttons(&cv, snap, hover_act, green);
    if (snap->interactive) {
        ui_draw_text_scaled(&cv, 300u, 166u, "ESC", 4u, 2u, green);
    }
}
