# Live VRAM tilemap update (tile-indexed fonts) — Design

Date: 2026-06-22
Status: Approved

## Problem

The translation toggle patches the in-memory ROM, which only affects text the game draws
*after* the toggle. Text already drawn lives in VRAM and won't change until the game
redraws it. On static screens (the `txt_se1` demo; Pokémon's controls help) nothing
redraws, so the toggle appears to do nothing until a reset.

## Scope

This makes the toggle live on **tile-indexed-font** screens only — games where the BG
tilemap in VRAM holds character codes (tile index = a linear function of the character
byte). This covers simple games and many menus (e.g. Tonc `txt_se1`).

It explicitly does **not** cover blitted variable-width fonts (Pokémon Gen 3), where VRAM
holds rendered glyph pixels, not character codes. The algorithm self-verifies linearity
and safely no-ops on such games.

## Algorithm (validated against txt_se1)

Empirically, `txt_se1` stores "green" in its BG tilemap as 16-bit screen entries
`0x2047 0x2052 0x2045 0x2045 0x204E` at VRAM `0xF986`: low 10 bits = tile index, high bits
(`0x2000`) = palette/flip attributes. The mapping is linear: `tile = byte − 0x20`.

`TextTranslation::buildVramEdits(const quint16* vram, int nEntries, ...)` (pure, testable):
1. For each entry: `origBytes = encode(original)`, `transBytes = encode(translated)`.
2. Scan VRAM screen entries for a run whose low-10-bit (`& 0x3FF`) consecutive **deltas**
   equal the consecutive deltas of `origBytes`. (Delta matching is font-base-agnostic.)
3. **Verify linearity:** `base = (vram[i] & 0x3FF) − origBytes[0]`; require
   `(vram[i+k] & 0x3FF) == base + origBytes[k]` for every k. If it fails, skip the entry.
   This is what makes non-linear (blitted) fonts safely no-op.
4. Build new entries: `newEntry[k] = (vram[i+k] & 0xFC00) | ((base + transByte[k]) & 0x3FF)`,
   preserving each entry's palette/flip attributes. If the translation is shorter, pad the
   remaining tiles with the space tile (`base + spaceByte`); if longer, truncate (the tile
   count is fixed by the original).
5. Return `[{index, originalEntry, newEntry}]`.

Ambiguity guard: if step 2 yields more than one candidate run for an entry, apply none for
that entry (avoid corrupting the wrong text) and log it.

## Apply / revert

`CoreController::applyTextTranslation`, already running under an `Interrupter`:
- On apply: after ROM patching, call `buildVramEdits` on `gba->video.vram`, write each
  `newEntry`, save `originalEntry` for revert, and call the renderer's `writeVRAM` dirty
  hook for each changed address so cached renderers refresh.
- On revert: restore the saved VRAM entries (and call `writeVRAM`), then clear.

Best-effort: only text *currently on screen* matches; the ROM patch still covers future
redraws. VRAM edits are not persisted across the game redrawing the screen (the game may
overwrite them), which is fine — the ROM patch makes the redraw come out translated anyway.

## Testing

- Unit test the pure `buildVramEdits` on a synthetic VRAM buffer: linear-font match
  produces correct attribute-preserving entries; non-linear buffer produces no edits;
  ambiguous match produces none.
- Headless: draw `txt_se1`, apply mid-run (no reset), screenshot shows `green→verde` live.
- GUI: toggle Text Translation on `txt_se1` flips the text without a reset.

## Out of scope
- Blitted/variable-width fonts (Pokémon). Affine BG / OBJ (sprite) text. Re-applying edits
  after the game redraws (not needed — ROM patch handles redraws).
