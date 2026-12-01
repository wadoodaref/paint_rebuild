"""Render the vendored Microsoft Paint 11 SVG icons at HIGH resolution.

make_icons_exact.py renders each glyph only at its tiny native viewBox size (12-24 px),
so the shell either showed it small or stretched a 20 px bitmap. The SVGs are vectors:
this script renders every mapped source icon again at 32/40/48/64 px (`<name>_<size>.png`)
so the shell can always scale DOWN from a larger render (bicubic) and stay crisp at any
DPI scale. The base `<name>.png` and the small exact-size variants are left untouched.
"""
from pathlib import Path

import resvg_py

from make_icons import ROOT, ICONS

SOURCE = ROOT / 'reference' / 'paint-11.2609.441.0' / 'ui-assets'
OUTPUT = ROOT / 'assets' / 'icons'
HI_SIZES = (32, 40, 48, 64)


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    written = 0
    for name, asset in ICONS.items():
        src = SOURCE / asset
        if not src.exists() or src.suffix.lower() != '.svg':
            continue
        for size in HI_SIZES:
            png = resvg_py.svg_to_bytes(svg_path=str(src), width=size, height=size,
                                        background=None, skip_system_fonts=True)
            (OUTPUT / f'{name}_{size}.png').write_bytes(png)
            written += 1
    print(f'high-resolution icon variants written: {written}')


if __name__ == '__main__':
    main()
