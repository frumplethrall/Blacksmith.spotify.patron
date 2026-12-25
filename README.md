# Blacksmith Spotify Overlay Patron (`frumplethrall/Blacksmith.spotify.patron`)

[![Latest Release](https://img.shields.io/github/v/release/frumplethrall/Blacksmith.spotify.patron?display_name=tag&label=Release)](https://github.com/frumplethrall/Blacksmith.spotify.patron/releases/latest)

**Blacksmith Spotify Overlay Patron (`spotify.patron`)** renders an interactive in-game Now Playing and playback-control widget for the macOS Spotify desktop client on top of [Blacksmith's Overlay Compositor Patron](https://github.com/frumplethrall/Blacksmith.overlay.patron)—remaining accessible across both windowed games and native macOS Full Screen Spaces.

Built strictly against the [Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk) with zero source coupling to `overlay.patron`, `spotify.patron` also serves as a reference Patron demonstrating dynamic peer-service discovery, hit-test click arbitration, and Blacksmith's declarative Patron hotkey bindings.

- **Capabilities Provided:** `feature.music_overlay`
- **Requires:** `feature.overlay` ([Blacksmith.overlay.patron](https://github.com/frumplethrall/Blacksmith.overlay.patron))
- **License:** [MIT License](LICENSE)

---

## How It Works

```mermaid
flowchart LR
    Spot["macOS Spotify Desktop Client\n(Track Metadata & Playback Control)"]
    Pat["spotify.patron (MH_BUNDLE)\nWidget Renderer & Declarative Hotkeys"]
    Ovl["overlay.patron (feature.overlay)\nHit-Test Arbitration & Z-Ordering"]
    Win["Blacksmith Game Window\n(Windowed & Full Screen Spaces)"]

    Spot <--> Pat
    Pat -->|"Overlay Surface & Hit Rects"| Ovl
    Ovl --> Win
```

- **Dynamic Peer Discovery:** Locates `overlay.patron` through Forge's service registry at runtime rather than linking against it, keeping overlay consumers decoupled from the compositor implementation.
- **Selective Input Capture:** Registers widget control bounds under hit-test arbitration so only clicks on playback buttons are consumed while pointer input elsewhere passes directly to the game.
- **Declarative Hotkeys:** Declares toggle and playback shortcuts in its Patron manifest so bindings remain configurable centrally from `Blacksmith.app`.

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
