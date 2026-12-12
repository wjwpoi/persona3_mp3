#!/usr/bin/env python3
"""
Generates firmware/include/p3r_cjk_font.h by merging LovyanGFX's built-in
lgfx_efont_cn_<sz> and lgfx_efont_ja_<sz> U8g2 bitmap fonts (identical bit-packing
headers), deduplicating shared glyphs and assembling a valid U8g2 Unicode LUT.
"""

import argparse
import os
import re
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
FW_DIR = os.path.dirname(SCRIPT_DIR)
EFONT_DIR = os.path.join(
    FW_DIR, ".pio", "libdeps", "waveshare-esp32-s3-zero", "LovyanGFX",
    "src", "lgfx", "Fonts", "efont"
)
OUT_PATH = os.path.join(FW_DIR, "include", "p3r_cjk_font.h")


def extract_u8g2_bytes(c_path: str, sym: str) -> bytes:
    with open(c_path, "r", encoding="utf-8", errors="ignore") as f:
        s = f.read()
    idx = s.find(sym + "[")
    if idx < 0:
        raise RuntimeError(f"Symbol {sym} not found in {c_path}")
    next_idx = s.find("const uint8_t lgfx_efont_", idx + 20)
    s2 = s[idx:next_idx] if next_idx > 0 else s[idx:]
    s2 = s2[s2.find("=") + 1 : s2.rfind(";")]
    out = bytearray()
    esc = {"n": 10, "r": 13, "t": 9, "\\": 92, '"': 34, "'": 39, "a": 7, "b": 8, "f": 12, "v": 11}
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', s2):
        lit = m.group(1)
        i = 0
        n = len(lit)
        while i < n:
            if lit[i] == "\\":
                i += 1
                if lit[i] in "01234567":
                    j = i
                    while j < n and j - i < 3 and lit[j] in "01234567":
                        j += 1
                    out.append(int(lit[i:j], 8))
                    i = j
                elif lit[i] == "x":
                    out.append(int(lit[i + 1 : i + 3], 16))
                    i += 3
                else:
                    out.append(esc.get(lit[i], ord(lit[i])))
                    i += 1
            else:
                out.append(ord(lit[i]))
                i += 1
    return bytes(out)


def parse_u8g2_unicode_glyphs(raw: bytes) -> dict:
    start_uni = 23 + ((raw[21] << 8) | raw[22])
    lut = start_uni
    pos = start_uni
    glyphs = {}
    while True:
        jump = (raw[lut] << 8) | raw[lut + 1]
        end_code = (raw[lut + 2] << 8) | raw[lut + 3]
        pos += jump
        lut += 4
        p2 = pos
        while p2 + 2 < len(raw):
            e = (raw[p2] << 8) | raw[p2 + 1]
            if e == 0:
                break
            sz = raw[p2 + 2]
            if sz == 0:
                break
            glyphs[e] = raw[p2 : p2 + sz]
            p2 += sz
        if end_code == 0xFFFF:
            break
    return glyphs


def keep_cjk_cp(cp: int) -> bool:
    return (
        (0x2000 <= cp <= 0x206F)
        or (0x2600 <= cp <= 0x26FF)
        or (0x3000 <= cp <= 0x30FF)
        or (0x4E00 <= cp <= 0x9FFF)
        or (0xFF00 <= cp <= 0xFFEF)
    )


def build_jis1_cp_set() -> set:
    cps = set()
    for b1 in range(0x81, 0x99):
        for b2 in range(0x40, 0xFD):
            if b2 == 0x7F:
                continue
            try:
                ch = bytes([b1, b2]).decode("cp932")
                if len(ch) == 1 and ord(ch) > 127:
                    cps.add(ord(ch))
            except Exception:
                pass
    return cps


def simulate_lgfx_get_glyph(font_bytes: bytes, encoding: int):
    """Exact Python mirror of lgfx::U8g2font::getGlyph(uint16_t encoding)."""
    idx = 23
    if encoding <= 255:
        if encoding >= ord("a"):
            idx += (font_bytes[19] << 8) | font_bytes[20]
        elif encoding >= ord("A"):
            idx += (font_bytes[17] << 8) | font_bytes[18]
        while font_bytes[idx + 1] != 0:
            if font_bytes[idx] == encoding:
                sz = font_bytes[idx + 1]
                return font_bytes[idx + 2 : idx + sz]
            idx += font_bytes[idx + 1]
        return None

    idx += (font_bytes[21] << 8) | font_bytes[22]
    lut = idx
    while True:
        jump = (font_bytes[lut] << 8) | font_bytes[lut + 1]
        e = (font_bytes[lut + 2] << 8) | font_bytes[lut + 3]
        idx += jump
        lut += 4
        if not (e < encoding):
            break
    while True:
        e = (font_bytes[idx] << 8) | font_bytes[idx + 1]
        if e == 0:
            break
        sz = font_bytes[idx + 2]
        if e == encoding:
            return font_bytes[idx + 3 : idx + sz]
        idx += sz
    return None


def build_font(size: int) -> bytes:
    cn_path = os.path.join(EFONT_DIR, "lgfx_efont_cn.c")
    ja_path = os.path.join(EFONT_DIR, "lgfx_efont_ja.c")
    cn_raw = extract_u8g2_bytes(cn_path, f"lgfx_efont_cn_{size}")
    ja_raw = extract_u8g2_bytes(ja_path, f"lgfx_efont_ja_{size}")

    assert cn_raw[1:17] == ja_raw[1:17], (
        f"Bit-packing header mismatch for size={size}: {list(cn_raw[1:17])} != {list(ja_raw[1:17])}"
    )

    ascii_prefix = cn_raw[: 23 + ((cn_raw[21] << 8) | cn_raw[22])]
    cn_g = parse_u8g2_unicode_glyphs(cn_raw)
    ja_g = parse_u8g2_unicode_glyphs(ja_raw)
    jis1 = build_jis1_cp_set()

    merged = {cp: blob for cp, blob in cn_g.items() if keep_cjk_cp(cp)}
    ja_added = 0
    for cp, blob in ja_g.items():
        if cp not in merged and keep_cjk_cp(cp) and (
            cp in jis1 or (0x3000 <= cp <= 0x30FF) or (0xFF00 <= cp <= 0xFFEF)
        ):
            merged[cp] = blob
            ja_added += 1

    sorted_cps = sorted(merged.keys())
    chunk_size = 64
    chunks = [sorted_cps[i : i + chunk_size] for i in range(0, len(sorted_cps), chunk_size)]
    chunk_blobs = [b"".join(merged[cp] for cp in ch) + b"\x00\x00" for ch in chunks]

    lut = bytearray()
    for k, ch in enumerate(chunks):
        jump = (4 * len(chunks)) if k == 0 else len(chunk_blobs[k - 1])
        assert jump <= 0xFFFF, f"Chunk jump overflow: {jump}"
        end_code = 0xFFFF if k == len(chunks) - 1 else ch[-1]
        lut += bytes([(jump >> 8) & 0xFF, jump & 0xFF, (end_code >> 8) & 0xFF, end_code & 0xFF])

    font_data = bytes(ascii_prefix) + bytes(lut) + b"".join(chunk_blobs)

    # Strict U8g2font::getGlyph verification across ASCII, all merged glyphs, and edge misses
    for code in range(0x20, 0x7F):
        g_orig = simulate_lgfx_get_glyph(cn_raw, code)
        g_new = simulate_lgfx_get_glyph(font_data, code)
        assert g_new == g_orig and g_new is not None, f"ASCII mismatch at 0x{code:02X}"

    for cp in sorted_cps:
        g = simulate_lgfx_get_glyph(font_data, cp)
        assert g == merged[cp][3:], f"Unicode mismatch at U+{cp:04X}"

    for miss_cp in (0x0410, 0x4DFF, 0x9FFE, 0xFFFE):
        if miss_cp not in merged:
            assert simulate_lgfx_get_glyph(font_data, miss_cp) is None

    sample_titles = [
        "キミの記憶",
        "全ての人の魂の詩",
        "巌戸台分寮",
        "テレキャスター・ストライプ",
        "助眠雨声掏耳轻语中文歌单分区",
        "女神异闻录3结城理",
    ]
    for title in sample_titles:
        for ch in title:
            assert simulate_lgfx_get_glyph(font_data, ord(ch)) is not None, f"Missing glyph for {ch}"

    print(
        f"[OK] Built merged {size}px CN+JA U8g2 font: {len(sorted_cps)} Unicode glyphs "
        f"(+{ja_added} JA), {len(font_data)} bytes ({len(font_data)/1024:.1f} KB)"
    )
    return font_data


def write_header(font_data: bytes, size: int):
    os.makedirs(os.path.dirname(OUT_PATH), exist_ok=True)
    with open(OUT_PATH, "w", encoding="utf-8", newline="\n") as f:
        f.write("#pragma once\n")
        f.write("#include <pgmspace.h>\n")
        f.write("#include <LovyanGFX.hpp>\n\n")
        f.write(f"// Auto-generated merged {size}px Simplified Chinese + Japanese + ASCII U8g2 font\n")
        f.write(f"// Total size: {len(font_data)} bytes\n")
        f.write(f"static const uint8_t p3r_cjk_{size}_data[{len(font_data)}] PROGMEM = {{\n")
        for off in range(0, len(font_data), 24):
            row = ",".join(f"0x{b:02X}" for b in font_data[off : off + 24])
            comma = "," if off + 24 < len(font_data) else ""
            f.write(f"    {row}{comma}\n")
        f.write("};\n\n")
        f.write(f"static const lgfx::U8g2font P3R_CJK_FONT(p3r_cjk_{size}_data);\n")
    print(f"[OK] Wrote {OUT_PATH}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--size", type=int, default=16, choices=(14, 16))
    args = parser.parse_args()
    data = build_font(args.size)
    write_header(data, args.size)


if __name__ == "__main__":
    main()
