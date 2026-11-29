"""Render the vendored Microsoft Paint 11 SVG icons at exact UI sizes.

The shell draws glyphs at 16/18/20/24 px. Supplying PNGs rendered natively at
those sizes avoids GDI AlphaBlend downscaling blur ("hazy" icons). Source SVGs
are the read-only copies in reference/paint-11.2609.441.0/ui-assets; no new
Microsoft asset is fetched and nothing is linked into the executable.
"""
from pathlib import Path
from PIL import Image
import resvg_py

from make_icons import ROOT, ICONS

SOURCE = ROOT / 'reference' / 'paint-11.2609.441.0' / 'ui-assets'
OUTPUT = ROOT / 'assets' / 'icons'
SIZES = (16, 18, 20, 24)


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    rendered = 0
    for name, asset in ICONS.items():
        src = SOURCE / asset
        if not src.exists():
            print(f'MISSING {src}')
            continue
        for size in SIZES:
            if asset.lower().endswith('.svg'):
                data = resvg_py.svg_to_bytes(
                    svg_path=str(src), width=size, height=size,
                    background=None, skip_system_fonts=True,
                )
                (OUTPUT / f'{name}_{size}.png').write_bytes(data)
            else:
                img = Image.open(src).convert('RGBA')
                img = img.resize((size, size), Image.LANCZOS)
                img.save(OUTPUT / f'{name}_{size}.png')
            if size == 24:
                (OUTPUT / f'{name}.png').write_bytes((OUTPUT / f'{name}_{size}.png').read_bytes())
            rendered += 1
    print(f'exact-size icons written: {rendered}')


if __name__ == '__main__':
    main()
