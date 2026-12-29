#!/usr/bin/env python3
"""Turns the bitmap font unscii-16 (public domain, github.com/viznut/unscii, fontfiles/unscii-16.hex) into the outline font the app
embeds, src/app/font_unscii.inc: every glyph's pixels joined into solid shapes, so FreeType can hint them like any other face.

    tools/make_pixel_font.py unscii-16.hex        (needs: pip install fonttools)
"""
import sys
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

PIXEL, WIDTH, HEIGHT, DESCENT = 64, 8, 16, 3   # font units in a pixel; the cell; the rows under the baseline
# Latin-1, dashes and quotes, arrows, maths, boxes and shapes: what the UI writes (as the Plex subset)
RANGES = [(0x20, 0x7E), (0xA0, 0xFF), (0x2010, 0x2026), (0x2190, 0x21FF), (0x2200, 0x22FF), (0x2500, 0x25FF), (0x2660, 0x266F)]


def outlines(rows):
    """The borders of the lit pixels as closed loops of corners, solid on the right-hand side (as TrueType wants)."""
    lit = {(x, y) for y, row in enumerate(rows) for x in range(WIDTH) if row >> (WIDTH - 1 - x) & 1}
    edges = {}   # from corner -> the corners it goes to; y grows downwards here
    for x, y in lit:
        for beside, a, b in (((x, y - 1), (x, y), (x + 1, y)), ((x + 1, y), (x + 1, y), (x + 1, y + 1)),
                             ((x, y + 1), (x + 1, y + 1), (x, y + 1)), ((x - 1, y), (x, y + 1), (x, y))):
            if beside not in lit:
                edges.setdefault(a, []).append(b)
    loops = []
    while edges:
        start = at = min(edges)
        loop, way = [], None
        while True:
            ends = edges[at]
            # two pixels that touch at a corner: turn right, so each keeps its own outline
            right = (at[0] - way[1], at[1] + way[0]) if way else None
            to = right if right in ends else ends[0]
            ends.remove(to)
            if not ends:
                del edges[at]
            step = (to[0] - at[0], to[1] - at[1])
            if step != way:
                loop.append(at)
            at, way = to, step
            if at == start:
                break
        loops.append(loop)
    return loops


def main():
    bitmaps = {}
    for line in Path(sys.argv[1]).read_text().split():
        code, bits = line.split(":")
        if len(bits) == 32 and any(a <= int(code, 16) <= b for a, b in RANGES):   # (32 digits: a glyph one cell wide)
            bitmaps[int(code, 16)] = bytes.fromhex(bits)
    glyphs, names = {".notdef": TTGlyphPen(None).glyph()}, {}
    for code, rows in sorted(bitmaps.items()):
        pen = TTGlyphPen(None)
        for loop in outlines(rows):
            points = [(x * PIXEL, (HEIGHT - DESCENT - y) * PIXEL) for x, y in loop]
            pen.moveTo(points[0])
            for point in points[1:]:
                pen.lineTo(point)
            pen.closePath()
        names[code] = f"u{code:04X}"
        glyphs[names[code]] = pen.glyph()
    font = FontBuilder(HEIGHT * PIXEL, isTTF=True)
    font.setupGlyphOrder(list(glyphs))
    font.setupCharacterMap(names)
    font.setupGlyf(glyphs)
    font.setupHorizontalMetrics({name: (WIDTH * PIXEL, getattr(glyph, "xMin", 0)) for name, glyph in glyphs.items()})
    font.setupHorizontalHeader(ascent=(HEIGHT - DESCENT) * PIXEL, descent=-DESCENT * PIXEL)
    font.setupNameTable({"familyName": "Unscii 16 outline", "styleName": "Regular"})
    font.setupOS2(sTypoAscender=(HEIGHT - DESCENT) * PIXEL, sTypoDescender=-DESCENT * PIXEL)
    font.setupPost(isFixedPitch=1)
    font.font["head"].created = font.font["head"].modified = 0   # (the same bytes every time)
    font.font.recalcTimestamp = False
    root = Path(__file__).resolve().parent.parent
    ttf = root / "build" / "unscii.ttf"
    ttf.parent.mkdir(exist_ok=True)
    font.save(ttf)
    data = ttf.read_bytes()
    out = ["// unscii-16 by Viznut (public domain), its pixels traced into outlines by tools/make_pixel_font.py. Not edited by hand.",
           "static const unsigned char kUnscii[] = {"]
    out += ["  " + ",".join(map(str, data[i:i + 40])) + "," for i in range(0, len(data), 40)]
    (root / "src/app/font_unscii.inc").write_text("\n".join(out + ["};", ""]))
    print(len(glyphs) - 1, "glyphs,", len(data), "bytes")


main()
