"""Render sibling-project ribbon glyphs at the exact sizes the shell draws.

The ppt_*.png assets were copied from ppt_rebuild with owner permission. Their
source PNGs are small; drawing them stretched produces soft glyphs. Emit
<name>_16/18/20/24.png so GetIconAtSize() can pick a native-size variant.
"""
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'assets' / 'icons'
SIZES = (16, 18, 20, 24)


def main():
    for src in sorted(OUT.glob('ppt_*.png')):
        if any(ch.isdigit() for ch in src.stem.split('_')[-1]):
            continue  # already a size variant
        base = Image.open(src).convert('RGBA')
        for size in SIZES:
            im = base.copy()
            im.thumbnail((size, size), Image.LANCZOS)
            canvas = Image.new('RGBA', (size, size), (0, 0, 0, 0))
            canvas.alpha_composite(im, ((size - im.width) // 2, (size - im.height) // 2))
            canvas.save(OUT / f'{src.stem}_{size}.png')
        print(f'{src.name}: {len(SIZES)} variants')


if __name__ == '__main__':
    main()
