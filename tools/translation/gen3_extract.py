#!/usr/bin/env python3
"""Extract Gen 3 (Japanese) Pokemon text from a GBA ROM.
Builds the byte->char table, scans for 0xFF-terminated strings of valid
characters at string boundaries, and emits offset/length/text records."""
import sys, json

# --- Gen 3 Japanese character table (from pret charmap.txt, JP interpretation) ---
HIRA = "あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをんぁぃぅぇぉゃゅょがぎぐげござじずぜぞだぢづでどばびぶべぼぱぴぷぺぽっ"
KATA = "アイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワヲンァィゥェォャュョガギグゲゴザジズゼゾダヂヅデドバビブベボパピプペポッ"
table = {}
table[0x00] = " "
for i, c in enumerate(HIRA):  # 0x01..0x50
    table[0x01 + i] = c
for i, c in enumerate(KATA):  # 0x51..0xA0
    table[0x51 + i] = c
for i in range(10):           # 0xA1..0xAA digits
    table[0xA1 + i] = chr(ord('0') + i)
table.update({0xAB: "！", 0xAC: "？", 0xAD: "。", 0xAE: "ー", 0xB0: "‥", 0xB8: "、"})
for i in range(26):           # 0xBB..0xD4 A-Z
    table[0xBB + i] = chr(ord('A') + i)
for i in range(26):           # 0xD5..0xEE a-z
    table[0xD5 + i] = chr(ord('a') + i)

NEWLINE = {0xFA, 0xFB, 0xFE}  # scroll / paragraph / newline
EOS = 0xFF
CTRL2 = {0xFC, 0xFD}          # control + 1 following byte (placeholder/cmd); skip 2

def is_text(b):
    return b in table

def decode_at(rom, start, maxlen=250):
    """Try to decode a string starting at `start`. Returns (text, bytelen, nreal) or None."""
    i = start
    out = []
    nreal = 0
    end = min(len(rom), start + maxlen)
    while i < end:
        b = rom[i]
        if b == EOS:
            return ("".join(out), i - start + 1, nreal)
        if b in NEWLINE:
            out.append(" "); i += 1; continue
        if b in CTRL2:
            if i + 1 >= end: return None
            out.append("{%02X%02X}" % (b, rom[i+1])); i += 2; continue
        if b in table:
            out.append(table[b]); nreal += 1; i += 1; continue
        return None  # invalid byte -> not a clean string
    return None      # ran past maxlen without terminator

def main():
    rom = open(sys.argv[1], "rb").read()
    n = len(rom)
    data_end = 0x6C7D38   # padding starts here in FireRed JP
    min_real = int(sys.argv[3]) if len(sys.argv) > 3 else 4
    BASE = 0x08000000
    # 1) Scan word-aligned positions for pointers into the data region.
    found = {}  # target offset -> record
    for p in range(0, n - 4, 4):
        val = int.from_bytes(rom[p:p+4], "little")
        if val < BASE or val >= BASE + n:
            continue
        tgt = val - BASE
        if tgt <= 0 or tgt >= data_end:
            continue
        if tgt not in found:
            r = decode_at(rom, tgt)
            if r and r[2] >= min_real and rom[tgt-1] == EOS:
                found[tgt] = {"offset": tgt, "len": r[1], "real": r[2], "text": r[0], "ptrs": []}
        if tgt in found:
            found[tgt]["ptrs"].append(p)
    # 2) Quality filter: keep strings that are mostly Japanese (kana/punct), not
    #    binary data that coincidentally decoded (those have scattered Latin).
    kana = set(HIRA + KATA + "！？。ー‥、")
    clean = []
    for r in found.values():
        chars = [c for c in r["text"] if c != " " and not c.startswith("{")]
        nk = sum(1 for c in r["text"] if c in kana)
        nl = sum(1 for c in r["text"] if ('A' <= c <= 'Z') or ('a' <= c <= 'z'))
        if nk >= 4 and nl <= nk * 0.25:
            r["kana"] = nk
            clean.append(r)
    clean.sort(key=lambda x: x["offset"])
    out = sys.argv[2]
    json.dump(clean, open(out, "w"), ensure_ascii=False, indent=1)
    print(f"extracted {len(found)} referenced strings, {len(clean)} clean Japanese -> {out}")
    for r in sorted(clean, key=lambda x: -x["kana"])[:16]:
        print(f"  0x{r['offset']:06X} ({r['len']:3d}B, {len(r['ptrs'])}ptr) {r['text'][:50]}")

main()
