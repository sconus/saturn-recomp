#!/usr/bin/env python3
"""Writes runtime/frontend/font.c from the FONT table in draw_art.py.

    python3 tools/art/mkfont.py
"""
import importlib.util
import os

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('draw_art', os.path.join(here, 'draw_art.py'))
art = importlib.util.module_from_spec(spec)
spec.loader.exec_module(art)

lines = []
for code in range(32, 128):
    ch = chr(code)
    rows = art.EXTRA.get(code) or art.FONT.get(ch.upper() if 'a' <= ch <= 'z' else ch)
    rows = list(rows) + ['.....'] * (7 - len(rows))
    vals = [int(r.replace('#', '1').replace('.', '0'), 2) for r in rows]
    name = 'backslash' if ch == '\\' else ('block' if code == 127 else repr(ch))
    lines.append('    { %s },  /* %s */' % (', '.join('0x%02X' % v for v in vals), name))

path = os.path.join(here, '..', '..', 'runtime', 'frontend', 'font.c')
src = open(path).read()
start = src.index('static const uint8_t glyphs[96][7] = {\n') + len('static const uint8_t glyphs[96][7] = {\n')
end = src.index('\n};', start)
open(path, 'w').write(src[:start] + '\n'.join(lines) + src[end:])
