"""Accent-coloured variants of the ribbon icons that are plain monochrome glyphs in Paint 11's
own SVG set (Select, Free-form select, Brushes, Text) plus a dedicated Stickers heart.

The Paint 11 SVGs for these are black/gray only; no coloured source exists (real Paint 11 and
Paint 3D show them plain too). The colours used here are the ones Paint 11's own coloured icons
already use: accent blue #005FB7, orange #FF6327, pink #F6AEAC. Run AFTER make_icons_exact.py and
make_icons_hires.py (it overwrites assets/icons/<name>*.png for these names only).
"""
import re
import tempfile
from pathlib import Path

import resvg_py

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'reference' / 'paint-11.2609.441.0' / 'ui-assets'
OUTPUT = ROOT / 'assets' / 'icons'
BLUE = '#005FB7'
SIZES = (16, 18, 20, 24, 32, 40, 48, 64)


def recolor_black(svg: str, color: str) -> str:
    svg = re.sub(r'fill="black"( fill-opacity="[0-9.]+")?', f'fill="{color}"', svg)
    return re.sub(r'stroke="black"( stroke-opacity="[0-9.]+")?', f'stroke="{color}"', svg)


def brush(svg: str) -> str:
    return svg.replace('fill="gray"', f'fill="{BLUE}"')


HEART = ('<svg viewBox="0 0 18 18" fill="none" xmlns="http://www.w3.org/2000/svg">'
         '<path d="M4.81489 3.09929C4.32168 3.18975 3.64247 3.49946 3.0748 4.03309C2.50714 4.56673 2.05102 5.32429 '
         '2.004 6.31045C1.91002 8.28141 3.45019 11.1655 9 15C14.5498 11.1655 16.09 8.28141 15.996 6.31045C15.949 '
         '5.32429 15.4929 4.56673 14.9252 4.03309C14.3575 3.49946 13.6783 3.18975 13.1851 3.09929C11.7512 2.8363 '
         '10.4219 3.64053 9.25846 4.51911L9 4.71429L8.74154 4.51911C7.57814 3.64053 6.24885 2.8363 4.81489 3.09929Z" '
         'fill="#F6AEAC" stroke="#D13438" stroke-width="1"/></svg>')

JOBS = {
    'select': (SOURCE / 'RectangularSelectionLarge.svg', lambda s: recolor_black(s, BLUE)),
    'freeform': (SOURCE / 'FreeFormSelectionLarge.svg', lambda s: recolor_black(s, BLUE)),
    'brush': (SOURCE / 'BrushIcon.svg', brush),
    'text': (SOURCE / 'TextTool.svg', lambda s: recolor_black(s, BLUE)),
    'heart_sticker': (None, None),
}


def native(svg: str) -> int:
    m = re.search(r'viewBox="\s*0\s+0\s+(\d+)\s+(\d+)\s*"', svg)
    return min(int(m.group(1)), int(m.group(2))) if m else 24


def main():
    with tempfile.TemporaryDirectory() as tmp:
        for name, (src, fn) in JOBS.items():
            svg = HEART if src is None else fn(src.read_text(encoding='utf-8'))
            path = Path(tmp) / f'{name}.svg'
            path.write_text(svg, encoding='utf-8')
            n = native(svg)
            sizes = [(f'{name}.png', n)] + [(f'{name}_{s}.png', s) for s in SIZES if s >= 16 and (s >= n or s in (16, 18, 20, 24))]
            for fname, size in sizes:
                png = resvg_py.svg_to_bytes(svg_path=str(path), width=size, height=size, background=None, skip_system_fonts=True)
                (OUTPUT / fname).write_bytes(png)
            print(f'{name}: {len(sizes)} files')


if __name__ == '__main__':
    main()
