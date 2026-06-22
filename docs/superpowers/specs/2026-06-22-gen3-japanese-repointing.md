# Japanese game translation via pointer-repointing — as-built

Date: 2026-06-22
Status: Implemented (proof-of-concept), tested on Pokémon FireRed (Japan), `BPRJ`.

## Why this extends the original POC

The original feature ([2026-06-21 design](2026-04-02 placeholder)) patched text **in place,
length-bounded**. That works when the replacement is the same length or shorter (e.g.
English→Spanish, or English→shorter). Japanese→English almost always **expands** (one
byte per kana vs. multiple bytes per English word), so in-place patching can't hold it.

The standard romhacking answer is **pointer repointing**: write the longer string into
free ROM space and rewrite the 32-bit pointer(s) that reference the original. Gen 3
Pokémon text is uncompressed, custom-encoded, `0xFF`-terminated, and pointer-referenced —
and FireRed (JP) has ~5.4 MB of `0xFF` free space at `0x6C7D38` — so this is tractable.

## What was built

### Extraction (`tools/translation/gen3_extract.py`)
Builds the Gen 3 Japanese byte↔char table (hiragana `0x01-0x50`, katakana `0x51-0xA0`,
digits `0xA1-0xAA`, Latin `0xBB-0xEE`, controls `0xFA/FB/FE`, terminator `0xFF`). Does
**pointer-driven extraction**: scans for `0x08XXXXXX` pointers that reference clean
terminated strings, keeping the pointer locations and filtering to mostly-Japanese text.

### Generation (`tools/translation/gen3_make_json.py`)
Given a ROM, the extraction output, and a translations file (offsets + English), decodes
each original from the ROM (byte-exact, controls included), carries the pointer list, and
emits the emulator JSON.

### Emulator (extended JSON schema + `TextTranslation`)
The JSON gained three optional fields and per-entry pointers:
- `terminator` — byte that ends a string (`0xFF` for Gen 3); used to pad in-place fits so
  they truncate cleanly, and appended to repointed strings.
- `freeSpace` — ROM offset where repointed (expanded) strings are written sequentially.
- entry `ptrs` — pointer locations to rewrite when the translation can't fit in place.

`TextTranslation::buildPatches` now decides per entry:
- **fits in place** (`encoded ≤ original span`): patch the bytes, pad with the terminator.
- **too long + has `ptrs` + `freeSpace`**: write `translated + terminator` into free space,
  and rewrite each pointer to `0x08000000 + freeOffset`.
- else: skip + log.

Both cases are expressed as the same `{offset, original, replacement}` write triples, so
the existing `CoreController` apply/revert (memcpy + saved originals) is unchanged.

## Result (tested)

On FireRed (JP), controls help screen:
- `0x3DD46C` "そうさ せつめい" → **"CONTROLS"** — in-place.
- `0x1A9FA0` "いろいろな ボタンを よくつかう\nじゅんばんで せつめい します。" → **"Buttons are
  explained\nin order of use"** — repointed (1 pointer at `0x12F758` rewritten into free
  space). The game dereferenced the patched pointer and rendered English.

Proof: before/after screenshots were captured during development but are not committed
here, since they contain copyrighted game imagery. Regenerate them from a legally-owned
ROM with `tools/translation/` (see that directory's README).

## Honest limitations / next steps
- **Finding all pointers** is heuristic (we scan for 32-bit references). A string
  referenced by a computed/relative pointer, or stored in a multi-pointer table, may be
  missed or only partly repointed. Verify per string.
- **Line wrapping**: Gen 3 text boxes are variable-width; long English needs manual
  `\n`/`\p`. The generator doesn't auto-wrap yet.
- **Control codes mid-string** (`FC` color/font, `FD` placeholders like the player name)
  are preserved only if represented in the table; complex ones can desync extraction.
- **Translation quality**: the LLM step currently uses hand-authored translations for the
  demo entries; wiring an automated LLM pass over the full extraction is the remaining
  piece of "tool A".
- No game text is committed: only offsets + English translations live in the repo; the
  Japanese originals are decoded from the user's own ROM at generation time.
