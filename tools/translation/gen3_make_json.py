#!/usr/bin/env python3
"""Build the emulator translation JSON for a Pokemon Gen 3 (Japanese) ROM.

Inputs:
  - the ROM (to decode each original string + verify, byte-exact)
  - the extraction JSON from gen3_extract.py (to get pointer locations per string)
  - a translations file: [{"offset":"0x..","translated":"English\\ntext"}, ...]

The decoded Japanese originals are taken from the ROM at generation time and are NOT
stored in this repo; only offsets + English translations live in the translations file.

Usage:
  python3 gen3_make_json.py <rom> <extraction.json> <translations.json> <out.json>
"""
import sys, json

HIRA = "あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをんぁぃぅぇぉゃゅょがぎぐげござじずぜぞだぢづでどばびぶべぼぱぴぷぺぽっ"
KATA = "アイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワヲンァィゥェォャュョガギグゲゴザジズゼゾダヂヅデドバビブベボパピプペポッ"

def build_table():
    b2c = {0x00: " "}
    for i, c in enumerate(HIRA): b2c[1 + i] = c
    for i, c in enumerate(KATA): b2c[0x51 + i] = c
    for i in range(10): b2c[0xA1 + i] = str(i)
    # Map the punctuation bytes to ASCII so English translations encode (the JP font
    # renders these byte values as ！？。ー、 — close enough, and originals round-trip).
    b2c.update({0xAB: "!", 0xAC: "?", 0xAD: ".", 0xAE: "-", 0xB0: "‥", 0xB8: ",",
                0xB1: '"', 0xB3: "'"})  # quote + apostrophe for English
    for i in range(26): b2c[0xBB + i] = chr(65 + i)
    for i in range(26): b2c[0xD5 + i] = chr(97 + i)
    b2c[0xFE] = "\n"; b2c[0xFA] = "\r"; b2c[0xFB] = "\f"  # line/paragraph/scroll controls
    return b2c

def decode(rom, off, b2c):
    out = []
    i = off
    while i < len(rom) and rom[i] != 0xFF:
        b = rom[i]
        if b in (0xFC, 0xFD, 0xF7, 0xF8, 0xF9):
            # 2-byte control (placeholder / colour / button-icon): emit a raw {hex} token
            out.append("{%02X%02X}" % (b, rom[i + 1])); i += 2; continue
        if b not in b2c:
            return None  # contains a byte we can't represent; skip
        out.append(b2c[b]); i += 1
    return "".join(out)

def main():
    rom = open(sys.argv[1], "rb").read()
    extraction = {r["offset"]: r for r in json.load(open(sys.argv[2]))}
    translations = json.load(open(sys.argv[3]))
    b2c = build_table()
    table = {"%02x" % k: v for k, v in b2c.items()}

    entries = []
    for t in translations:
        off = int(t["offset"], 16)
        original = decode(rom, off, b2c)
        if original is None:
            print(f"  warn: 0x{off:06X} not cleanly decodable, skipping"); continue
        entry = {"offset": "0x%X" % off, "original": original, "translated": t["translated"]}
        # Pointer locations for repointing: explicit ones in the translations file win
        # (needed for short labels below the extractor's threshold); else from extraction.
        rec = extraction.get(off)
        if "ptrs" in t:
            entry["ptrs"] = t["ptrs"]
        elif rec and rec.get("ptrs"):
            entry["ptrs"] = ["0x%X" % p for p in rec["ptrs"]]
        entries.append(entry)

    data = {
        "gameCode": "BPRJ",
        "title": "Pokemon FireRed (Japan) - translation demo",
        "fill": "0xFF",            # pad in-place fits with the terminator (clean truncation)
        "terminator": "0xFF",      # Gen 3 strings end with 0xFF
        "freeSpace": "0x6C7D38",   # ~5.4 MB of 0xFF padding; repointed text is written here
        "table": table,
        "entries": entries,
    }
    json.dump(data, open(sys.argv[4], "w"), ensure_ascii=False, indent=1)
    print(f"wrote {len(entries)} entries -> {sys.argv[4]}")

main()
