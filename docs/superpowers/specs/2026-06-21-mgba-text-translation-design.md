# mgba Text Translation (toggleable in-memory ROM patching) — Design

Date: 2026-06-21
Status: Approved (POC)

## Goal

Add a simple, toggleable feature to mgba that replaces in-game text by patching the
in-memory ROM at load time, driven by a single human-editable JSON file per game.
This is "a romhack you can switch on and off." The intended longer-term producer of
the JSON is an offline LLM translation pass, one JSON per ROM/game code — but that
pipeline is out of scope for this POC, which ships one hand-made sample JSON to prove
the loop end to end.

### Hard constraints
- Must not corrupt save states. (mgba save states do not store the ROM image, so
  patching the in-memory ROM is safe — states reference the loaded ROM.)
- Must not break game logic. Achieved by patching **strictly in place and
  length-bounded**: replacement bytes never exceed the original byte span, never
  repoint, never shift offsets. The on-disk ROM file is never modified.

## The artifact — one JSON per game

Stored at `<configDir>/translations/<GAMECODE>.json`, where `<GAMECODE>` is the
4-character game code from the GBA header (offset 0xAC). Example:

```json
{
  "gameCode": "AXVE",
  "title": "Demo",
  "fill": "0x00",
  "table": { "00": " ", "41": "A", "42": "B", "...": "..." },
  "entries": [
    { "offset": "0x003F4A20", "original": "HELLO", "translated": "HOWDY" }
  ]
}
```

- `table`: byte → character map (decoding direction; natural for dumping). The loader
  inverts it to encode `translated` strings into game-font bytes. Embedded in the same
  file so the artifact is a single file (per user request).
- `fill`: byte (hex string) used to pad the remainder when the translation encodes to
  fewer bytes than the original span. Defaults to `0x00` if absent.
- `entries[]`: each keyed by `offset` (where to write — authoritative) plus `original`
  (human context **and** a safety check).

## Loading, matching, applying

On apply (see toggle semantics below):
1. Resolve `<configDir>/translations/<GAMECODE>.json`. If absent, no-op.
2. Parse with Qt's `QJsonDocument` (native; no new dependency).
3. Invert `table` to a char→byte map.
4. Ensure the in-memory ROM buffer is **writable** (see Writability below).
5. For each entry:
   - Encode `translated` to bytes via the inverted table. If any character is missing
     from the table, **skip + log** the entry.
   - At `offset`, decode the bytes currently present using `table` and compare to
     `original`. On mismatch (wrong ROM/region, or already-changed bytes), **skip +
     log**.
   - If `len(encoded) <= len(original span)`: write encoded bytes, pad the remainder of
     the original span with `fill`. Otherwise **skip + log** (never write longer).
   - Save the original bytes of the span so the patch can be reverted.

All "skip" paths are non-fatal and logged via mgba's logging; a bad entry never crashes
or corrupts the game.

## The toggle

- A persistent, checkable Qt menu item **"Text Translation"**, implemented as a
  `ConfigOption` (`translationEnabled`) so its state is saved to mgba's config and
  restored across sessions (same pattern as "Mute"/"Lock aspect ratio").
- Toggling **applies/reverts live in memory** using the saved original byte spans.
  Apply also runs automatically on game start when the option is enabled
  (hook `CoreController::started` → `Window::gameStarted`).
- Known POC limitation: text already drawn to the screen only reflects the change as
  the game redraws it (we patch ROM bytes, not the framebuffer).

## Writability of the ROM buffer

When mgba `mmap`s a ROM, `gba->memory.rom` is read-only (`gba->isPristine == true`);
writing would fault. Before the first patch we make the buffer writable by reusing
mgba's existing approach for ROM modification (`GBAApplyPatch` reallocates a writable
copy and sets `isPristine = false`). The implementation will either call into that path
or replicate its small writable-copy step. Verified during implementation.

## Implementation surface

All in the Qt frontend (`src/platform/qt/`), C++:
- A small `TextTranslation` helper (parse JSON, encode/decode via table, apply/revert
  against a `GBA*`), reachable from `CoreController`.
- `CoreController`: a method to apply/revert under an `Interrupter` (safe access to the
  emulation thread's `GBA*` via `thread()->core->board`).
- `Window.cpp`: register the `translationEnabled` `ConfigOption` + checkable menu item;
  call apply on `gameStarted` and on toggle.
- New config key `translationEnabled` (registered via `ConfigOption`, no change to the
  core `mCoreOptions` struct required for the POC).

GBA internals reached from C++ (already done elsewhere in the Qt frontend):
`gba->memory.rom` (`uint32_t*`), `gba->memory.romSize`, `gba->isPristine`, and the
header via `struct GBACartridge*` cast (`id`, `title`).

### Deviation from initial design
The original design proposed a core C module (`translation.c/.h`). Because mgba has no C
JSON parser and the feature is Qt-scoped, the logic instead lives in the Qt frontend
using `QJsonDocument`. Same behavior, fewer moving parts, no new dependency. Trade-off:
the feature is Qt-only (not SDL/libretro), which is acceptable for the POC.

## Demo deliverable

The emulator builds and launches with a ROM loaded and the **"Text Translation"** menu
item present and functional. To demonstrate visible text change we need a ROM whose text
encoding is known. Plan, in order of preference:
1. A freely-distributable homebrew GBA ROM that stores text as ASCII (e.g. a Tonc text
   demo), where the `table` is effectively ASCII and offsets are found with `strings`.
2. If none is readily available, build a tiny GBA ROM that prints a known ASCII string
   (requires an `arm-none-eabi` toolchain).

A matching sample `translations/<GAMECODE>.json` is shipped to prove the end-to-end loop.

## Out of scope (documented limitations)
- Compressed/LZ77 text blocks (load-time patching cannot reach them).
- Longer-than-original text / repointing.
- The offline dump + LLM tool that generates the JSON.
- Non-Qt frontends.
