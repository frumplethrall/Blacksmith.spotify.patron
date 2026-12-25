# Blacksmith Spotify Overlay Patron (`frumplethrall/Blacksmith.spotify.patron`)

The **Spotify Overlay Mini-Player Patron (`spotify.patron`)** adds a sleek, interactive in-game **Now Playing & playback control widget** directly inside your Blacksmith game window — rendered cleanly through `overlay.patron` so you can view tracks, play/pause, or skip songs without alt-tabbing out of fullscreen games.

- **Patron Version:** `0.1.0.1` (Minimum Blacksmith SDK: `0.4.2.0`, `sdk_abi = 1`)
- **Provides:** `feature.music_overlay`
- **Requires:** `feature.overlay` ([Blacksmith.overlay.patron](https://github.com/frumplethrall/Blacksmith.overlay.patron))
- **Category:** Overlay & HUD *(Optional)*

---

## How `spotify.patron` Works

```mermaid
flowchart LR
    SPOT["macOS Spotify App\n(Track Metadata & Playback Controls)"]
    PAT["spotify.patron (MH_BUNDLE)\nfeature.music_overlay · BGRA8 Widget Renderer"]
    OVL["overlay.patron (overlay.v1)\nHit-Test Rects · Click Arbitration · Z-Order"]
    WIN["Blacksmith Game Window\n(Visible in Windowed & Full Screen Spaces)"]

    SPOT <--> PAT
    PAT -->|"CPU BGRA8 Surface + Hit Rects"| OVL
    OVL --> WIN
```

- **Zero Cross-Repo Source Coupling:** Discovers `overlay.patron` dynamically at runtime via Forge's `"overlay.v1"` service contract (`bs_abi_patron_services.h`) and uses `P_OVL_INPUT_HITTEST` so only clicks on the mini-player buttons are consumed while the rest of the screen stays responsive to the game.

---

## Installing (Players)

- **Recommended (1-Click):** Open [Blacksmith](https://github.com/frumplethrall/Blacksmith) → **03 PATRONS** → install **`overlay.patron`** and **`spotify.patron`**.
- **Manual:** Download `spotify.patron.zip` from [Releases](https://github.com/frumplethrall/Blacksmith.spotify.patron/releases), unzip `spotify.patron`, and drop it into `~/Library/Application Support/Blacksmith/Patrons/`.

---

## Building, Auditing & Testing (Developers)

Built strictly against an installed **[Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk)** (`BLACKSMITH_SDK`, default `~/Library/Application Support/Blacksmith/SDK`):

```sh
make          # build signed build/spotify.patron (MH_BUNDLE)
make audit    # verify MH_BUNDLE, 1 export, 0 frameworks, 0 globals, deep codesign
make test     # run Spotify overlay Patron capability & surface tests
make release  # stage verified Release Build/Patrons/spotify.patron
make install  # install into ~/Library/Application Support/Blacksmith/Patrons/
```

---

## Valid Source & Releases

Ships a verified `blacksmith-source.json` (`kind = "patron"`) stamped with live SHA-256 checksums on every GitHub Release for one-click updates in Blacksmith.
