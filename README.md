# Blacksmith Spotify Overlay Patron (`frumplethrall/Blacksmith.spotify.patron`)

[![Latest Release](https://img.shields.io/github/v/release/frumplethrall/Blacksmith.spotify.patron?display_name=tag&label=Release)](https://github.com/frumplethrall/Blacksmith.spotify.patron/releases/latest)

This is literally just a Patron Demo to show what the Overlay layer can do.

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

## Installation & Build

- **Blacksmith App:** Install `overlay.patron` and `spotify.patron` from the **Patrons** tab in [Blacksmith.app](https://github.com/frumplethrall/Blacksmith). Blacksmith verifies every archive against [`blacksmith-source.json`](blacksmith-source.json) before installing into `~/Library/Application Support/Blacksmith/Patrons/`.
- **Building from Source:** Requires Apple Silicon macOS and an installed [Blacksmith SDK](https://github.com/frumplethrall/Blacksmith.sdk) (`BLACKSMITH_SDK`, default `~/Library/Application Support/Blacksmith/SDK`):
  ```sh
  make          # Build signed spotify.patron (MH_BUNDLE)
  make audit    # Verify bundle structure, single export, isolation, and codesign
  make test     # Run Spotify overlay capability and surface tests
  make install  # Install into ~/Library/Application Support/Blacksmith/Patrons/
  ```

---

## Licensing

- **Blacksmith Spotify Overlay Patron (`frumplethrall/Blacksmith.spotify.patron`):** [MIT License](LICENSE). Spotify is a trademark of Spotify AB; this project is independent and unaffiliated.
