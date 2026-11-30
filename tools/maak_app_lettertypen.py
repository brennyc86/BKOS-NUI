#!/usr/bin/env python3
"""Zet de lettertypen uit BKOS_NUI/lettertypen_data.h als app/fonts/<nr>.bin (nr = 1..N), in exact het
formaat van /bkos_font.bin op de boordcomputer (webapp.ino). Zo hoeft de app op github.io (bediening via
internet) geen lettertypen bij de boordcomputer op te halen.   python3 tools/maak_app_lettertypen.py"""
import re, struct, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
h = (root / 'BKOS_NUI' / 'lettertypen_data.h').read_text()
GN = int(re.search(r'#define BK_GLYPH_N (\d+)', h).group(1))
glyphs = {m.group(1): [tuple(map(int, g.split(','))) for g in re.findall(r'\{([\d,]+)\}', m.group(2))]
          for m in re.finditer(r'static const BkGlyph (BKL_\d+_\d)_G\[\] PROGMEM = \{(.*?)\};\n', h, re.S)}
data = {m.group(1): bytes(int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\d+', m.group(2)))
        for m in re.finditer(r'static const uint8_t (BKL_\d+_\d)_D\[\] PROGMEM = \{(.*?)\};', h, re.S)}
lijst = re.search(r'BK_LETTERTYPEN\[\] = \{(.*?)\n\};', h, re.S).group(1)
fonts = re.findall(r'\{"([^"]+)", \{\{(BKL_\d+)_1_G', lijst)
uit = root / 'app' / 'fonts'; uit.mkdir(parents=True, exist_ok=True)
for f, (naam, pre) in enumerate(fonts, start=1):
    b = bytearray(b'BKF1' + bytes([f, GN]))
    for s in range(1, 5):
        g = glyphs[f'{pre}_{s}']; d = data[f'{pre}_{s}']
        assert len(g) == GN, (naam, s, len(g))
        mx = max(off + w * hh for (adv, xo, yo, w, hh, off) in g)
        dlen = (mx + 1) // 2
        b += struct.pack('<I', dlen)
        for (adv, xo, yo, w, hh, off) in g: b += bytes([adv, xo, yo, w, hh]) + struct.pack('<I', off)
        b += d[:dlen] + bytes(max(0, dlen - len(d)))
    (uit / f'{f}.bin').write_bytes(b)
    print(f, naam, len(b))
