# Offline translation generator (work in progress)

Pipeline that produces the per-ROM JSON consumed by the emulator's Text Translation
feature (see ../../docs/superpowers/specs/).

## gen3_extract.py — Pokémon Gen 3 (Japanese) text extractor

Builds the Gen 3 Japanese byte↔char table (from pret's charmap), then does
**pointer-driven extraction**: scans the ROM for 32-bit pointers (`0x08XXXXXX`) that
reference clean `0xFF`-terminated strings, keeping the pointer locations (needed to
*repoint* expanded English text) and filtering to mostly-Japanese strings.

```bash
python3 gen3_extract.py "<rom>.gba" out.json [min_real_chars]
```

Output: `[{offset, len, real, text, ptrs:[...], kana}]`.

### Why pointers + repointing
Japanese is byte-compact (1 byte/kana); English is longer. In-place patching can't grow
a string, so JP→EN needs repointing: write the (longer) English into free ROM space and
update the pointer(s). FireRed (Japan) has ~5.4 MB of `0xFF` free space at `0x6C7D38`.

Note: run against a ROM you legally own. No game text is committed to this repo.
