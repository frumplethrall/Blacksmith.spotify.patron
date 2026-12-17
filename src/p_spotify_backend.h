/*
 * Blacksmith/patrons/patron_spotify/src/p_spotify_backend.h
 * Internal Spotify.app .sdef AppleScript command builder & response parser.
 */
#ifndef P_SPOTIFY_BACKEND_H
#define P_SPOTIFY_BACKEND_H

#include "p_spotify_contract.h"

int p_spotify_backend_parse(const char *raw, p_spotify_snapshot_t *out);
int p_spotify_backend_query(p_spotify_exec_fn_t exec_fn, void *exec_ctx,
                            p_spotify_snapshot_t *out);
int p_spotify_backend_send_cmd(p_spotify_exec_fn_t exec_fn, void *exec_ctx, uint32_t cmd);
int p_spotify_backend_seek(p_spotify_exec_fn_t exec_fn, void *exec_ctx, double pos_sec);

#endif /* P_SPOTIFY_BACKEND_H */
