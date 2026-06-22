# Toggleable in-memory text translation — overview (dev handoff)

A feature that replaces in-game text from a per-game JSON, behind a **Emulation → Text
Translation** toggle. It patches the in-memory ROM at load (and live-updates tile-indexed
on-screen text on toggle); the ROM file on disk and save states are never modified.

This is a working proof-of-concept (Qt frontend, GBA/Pokémon Gen 3 focus). Below is the
map; the `specs/` documents have the full design + as-built notes.

## How it works (one paragraph)
The game reads its text from ROM and renders it with its own font. We write *different
bytes* (encoded in the game's own character table) into the in-memory ROM, so when the
game next draws that text it comes out translated — we never touch the renderer. Short
translations are written **in place** (padded with the terminator). Longer ones (e.g.
Japanese→English, which expands) are **repointed**: the English is written into unused ROM
space and the 32-bit pointer(s) that referenced the original are rewritten to it. For
already-drawn **tile-indexed** screens, the toggle also rewrites the BG tilemap live.

## Code (Qt frontend, `src/platform/qt/`)
- **`TextTranslation.{h,cpp}`** — pure, testable engine: JSON parse, encode/decode via the
  game's table (incl. `{FD01}`-style raw control tokens), `buildPatches` (in-place +
  repoint as `{offset,original,replacement}` ROM-write triples), `buildVramEdits` (live
  tilemap rewrite for linear/tile-indexed fonts).
- **`CoreController.cpp`** — `applyTextTranslation(bool)`: resolves the JSON
  (`<configDir>/translations/<gameCode|romName|_default>.json`), makes the ROM writable
  (mirrors `GBAApplyPatch`), applies/reverts ROM patches + live VRAM edits under an
  `Interrupter`.
- **`Window.cpp`** — the persistent checkable menu item + apply on `gameStarted`.
- **`test/TextTranslation.t.cpp`, `test/VramEdits.t.cpp`** — standalone unit tests (build
  commands in their headers).

## JSON format
`{ gameCode, table (byte↔char), terminator, freeSpace, fill, entries:[{offset, original,
translated, ptrs?}] }`. See `specs/2026-06-22-gen3-japanese-repointing.md`.

## Offline generator (`tools/translation/`)
- **`gen3_extract.py`** — pointer-driven text extraction from a Gen 3 (JP) ROM.
- **`gen3_make_json.py`** — turns `[{offset, translated}]` + the ROM into the emulator JSON
  (decodes originals, builds the table, carries pointers).
- **`samples/firered_jp.translations.json`** — the hand-authored input that drove the
  FireRed (JP) demo (offsets + English only; no game text).

## Specs & demo
- `specs/` — design docs and as-built notes (POC, repointing, live VRAM).
- `demo/` — `txt_se1`/`bld_demo` (freely-distributable Tonc homebrew) + the headless render
  harness + proof images for the tile-indexed cases.

## Known limitations / next steps
- **Blitted variable-width fonts** (most polished commercial games, incl. Pokémon message
  boxes): translation works at load/next-redraw, but the live VRAM toggle no-ops (the
  tilemap holds sequential tiles, not character codes). True live there ⇒ reimplementing
  the game's text renderer.
- **Pointer finding is heuristic** — strings reached by computed/relative pointers may need
  explicit `ptrs` in the input.
- **No auto-wrapping** for repointed dialogue (insert `\n`/`{FB}` manually).
- **The translation step is currently hand-authored.** The intended next piece is an
  automated LLM pass over the extractor output to produce `*.translations.json`.
- **Input-widget text** (e.g. the kana name-entry keyboard) is not text data and isn't
  covered — it's a separate keyboard-layout port.
