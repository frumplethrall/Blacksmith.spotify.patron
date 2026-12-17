/*
 * Blacksmith/patrons/patron_spotify/src/p_spotify_backend.c
 * Pure-C23 local macOS Spotify.app controller & parser via Bellows bs_os_run_capture.
 *
 * Uses Spotify.app's official Spotify.sdef AppleScript dictionary and checks
 * `application "Spotify" is running` first so a closed Spotify app is never
 * auto-launched. Splits fields on ASCII Unit Separator (0x1F) so arbitrary
 * track/artist/album characters cannot corrupt parsing.
 *
 * ZERO Metal/ObjC/AppKit/CoreFoundation headers; ZERO mutable globals.
 */
#include "p_spotify_backend.h"
#include "bs_bellows_mem_ops.h"
#include "bs_bellows_os.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define P_SPOTIFY_EXEC_TIMEOUT_MS 1500u
#define P_SPOTIFY_FIELD_SEP       '\x1f'

/* NOTE: Never name an AppleScript variable `st` (reserved ordinal token in AppleScript). */
static const char kQueryScript[] =
    "if application \"Spotify\" is not running then return \"OFF\"\n"
    "tell application \"Spotify\"\n"
    "set sep to character id 31\n"
    "set pstate to player state as string\n"
    "set pvol to sound volume\n"
    "if pstate is \"stopped\" then return \"ON\" & sep & pstate & sep & pvol\n"
    "set curtrack to current track\n"
    "return \"ON\" & sep & pstate & sep & pvol & sep & (player position as string)"
    " & sep & (duration of curtrack as string) & sep & (name of curtrack)"
    " & sep & (artist of curtrack) & sep & (album of curtrack)\n"
    "end tell";

static const char *const kCmdScripts[6] = {
    NULL,
    "if application \"Spotify\" is running then tell application \"Spotify\" to playpause",
    "if application \"Spotify\" is running then tell application \"Spotify\" to next track",
    "if application \"Spotify\" is running then tell application \"Spotify\" to previous track",
    "if application \"Spotify\" is running then\n"
        "tell application \"Spotify\"\n"
        "set v to (sound volume) - 10\n"
        "if v < 0 then set v to 0\n"
        "set sound volume to v\n"
        "end tell\n"
        "end if",
    "if application \"Spotify\" is running then\n"
        "tell application \"Spotify\"\n"
        "set v to (sound volume) + 10\n"
        "if v > 100 then set v to 100\n"
        "set sound volume to v\n"
        "end tell\n"
        "end if",
};

static int run_exec(p_spotify_exec_fn_t exec_fn, void *exec_ctx, const char *script,
                    char *out_buf, size_t out_cap, size_t *out_len) {
    const char *argv[4] = { "/usr/bin/osascript", "-e", script, NULL };
    if (exec_fn) {
        return exec_fn(exec_ctx, argv, P_SPOTIFY_EXEC_TIMEOUT_MS, out_buf, out_cap, out_len);
    }
    return bs_os_run_capture(argv, P_SPOTIFY_EXEC_TIMEOUT_MS, out_buf, out_cap, out_len);
}

static size_t next_field(const char **cursor, char *dst, size_t dst_cap) {
    if (!cursor || !*cursor || !dst || dst_cap == 0u) return 0u;
    const char *p = *cursor;
    if (*p == '\0') {
        dst[0] = '\0';
        return 0u;
    }
    const char *sep = strchr(p, P_SPOTIFY_FIELD_SEP);
    size_t len = sep ? (size_t)(sep - p) : strlen(p);
    size_t keep = (len < dst_cap - 1u) ? len : (dst_cap - 1u);
    if (keep > 0u) (void)bs_mem_copy(NULL, dst, dst_cap, p, keep);
    dst[keep] = '\0';
    *cursor = sep ? (sep + 1) : (p + len);
    return keep;
}

static uint32_t parse_player_state(const char *s) {
    if (strcmp(s, "playing") == 0) return P_SPOTIFY_STATE_PLAYING;
    if (strcmp(s, "paused") == 0)  return P_SPOTIFY_STATE_PAUSED;
    return P_SPOTIFY_STATE_STOPPED;
}

int p_spotify_backend_parse(const char *raw, p_spotify_snapshot_t *out) {
    if (!raw || !out) return P_SPOTIFY_ERR_INVALID;
    uint32_t prev_vis   = out->visible;
    uint32_t prev_inter = out->interactive;
    (void)bs_mem_zero(NULL, out, sizeof(*out));
    out->visible     = prev_vis;
    out->interactive = prev_inter;

    char clean[512];
    size_t rlen = strlen(raw);
    while (rlen > 0u && (raw[rlen - 1u] == '\n' || raw[rlen - 1u] == '\r')) rlen--;
    if (rlen >= sizeof(clean)) rlen = sizeof(clean) - 1u;
    if (rlen > 0u) (void)bs_mem_copy(NULL, clean, sizeof(clean), raw, rlen);
    clean[rlen] = '\0';
    if (rlen == 0u || strcmp(clean, "OFF") == 0) return P_SPOTIFY_OK;

    const char *cur = clean;
    char tok[64];
    (void)next_field(&cur, tok, sizeof(tok));
    if (strcmp(tok, "ON") != 0) return P_SPOTIFY_ERR_STATE;
    out->running = 1u;

    (void)next_field(&cur, tok, sizeof(tok));
    out->state = parse_player_state(tok);

    (void)next_field(&cur, tok, sizeof(tok));
    long vol = strtol(tok, NULL, 10);
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    out->volume = (uint32_t)vol;
    if (out->state == P_SPOTIFY_STATE_STOPPED || *cur == '\0') return P_SPOTIFY_OK;

    (void)next_field(&cur, tok, sizeof(tok));
    double pos = strtod(tok, NULL);
    out->position_sec = (pos > 0.0) ? pos : 0.0;

    /* Spotify.app AppleScript reports `duration of current track` in milliseconds. */
    (void)next_field(&cur, tok, sizeof(tok));
    double dur_ms = strtod(tok, NULL);
    out->duration_sec = (dur_ms > 0.0) ? (dur_ms * 0.001) : 0.0;
    if (out->duration_sec > 0.0 && out->position_sec > out->duration_sec) {
        out->position_sec = out->duration_sec;
    }

    (void)next_field(&cur, out->track, sizeof(out->track));
    (void)next_field(&cur, out->artist, sizeof(out->artist));
    (void)next_field(&cur, out->album, sizeof(out->album));
    return P_SPOTIFY_OK;
}

int p_spotify_backend_query(p_spotify_exec_fn_t exec_fn, void *exec_ctx,
                            p_spotify_snapshot_t *out) {
    if (!out) return P_SPOTIFY_ERR_INVALID;
    char raw[512];
    size_t len = 0u;
    int rc = run_exec(exec_fn, exec_ctx, kQueryScript, raw, sizeof(raw), &len);
    if (rc != 0) {
        uint32_t prev_vis   = out->visible;
        uint32_t prev_inter = out->interactive;
        (void)bs_mem_zero(NULL, out, sizeof(*out));
        out->visible     = prev_vis;
        out->interactive = prev_inter;
        out->auth_denied = 1u;
        return P_SPOTIFY_ERR_STATE;
    }
    return p_spotify_backend_parse(raw, out);
}

int p_spotify_backend_send_cmd(p_spotify_exec_fn_t exec_fn, void *exec_ctx, uint32_t cmd) {
    if (cmd < P_SPOTIFY_CMD_PLAYPAUSE || cmd > P_SPOTIFY_CMD_VOL_UP) {
        return P_SPOTIFY_ERR_INVALID;
    }
    char raw[64];
    size_t len = 0u;
    int rc = run_exec(exec_fn, exec_ctx, kCmdScripts[cmd], raw, sizeof(raw), &len);
    return (rc == 0) ? P_SPOTIFY_OK : P_SPOTIFY_ERR_STATE;
}

int p_spotify_backend_seek(p_spotify_exec_fn_t exec_fn, void *exec_ctx, double pos_sec) {
    if (pos_sec < 0.0) pos_sec = 0.0;
    char script[160];
    (void)snprintf(script, sizeof(script),
                   "if application \"Spotify\" is running then "
                   "tell application \"Spotify\" to set player position to %.2f",
                   pos_sec);
    char raw[64];
    size_t len = 0u;
    int rc = run_exec(exec_fn, exec_ctx, script, raw, sizeof(raw), &len);
    return (rc == 0) ? P_SPOTIFY_OK : P_SPOTIFY_ERR_STATE;
}
