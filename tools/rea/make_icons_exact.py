"""Render the vendored Microsoft Paint 11 SVG icons at their source sizes.

Each SVG declares its own viewBox (16, 18 or 24 px). Rendering every glyph to
24 px made small source tools look oversized. This script renders the base PNG
at the native viewBox size and emits smaller exact-size variants only; the
shell clamps its draw size to the native size so icons are never enlarged.
"""
import re
from pathlib import Path
from PIL import Image
import resvg_py

from make_icons import ROOT, ICONS

SOURCE = ROOT / 'reference' / 'paint-11.2609.441.0' / 'ui-assets'
OUTPUT = ROOT / 'assets' / 'icons'
SIZES = (16, 18, 20, 24)


def native_size(src: Path) -> int:
    if src.suffix.lower() == '.svg':
        text = src.read_text(encoding='utf-8', errors='ignore')
        match = re.search(r'viewBox="\s*0\s+0\s+(\d+)\s+(\d+)\s*"', text)
        if match:
            return max(1, min(int(match.group(1)), int(match.group(2))))
    with Image.open(src) as img:
        return max(1, min(img.size))


def render(src: Path, size: int) -> bytes:
    if src.suffix.lower() == '.svg':
        return resvg_py.svg_to_bytes(
            svg_path=str(src), width=size, height=size,
            background=None, skip_system_fonts=True,
        )
    img = Image.open(src).convert('RGBA').resize((size, size), Image.LANCZOS)
    from io import BytesIO
    buf = BytesIO()
    img.save(buf, format='PNG')
    return buf.getvalue()


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    rendered = 0
    for name, asset in ICONS.items():
        src = SOURCE / asset
        if not src.exists():
            print(f'MISSING {src}')
            continue
        native = native_size(src)
        (OUTPUT / f'{name}.png').write_bytes(render(src, native))
        for size in SIZES:
            if size <= native:
                (OUTPUT / f'{name}_{size}.png').write_bytes(render(src, size))
            rendered += 1
        print(f'{name}: native {native}px')
    print(f'exact/native icons written: {rendered}')


if __name__ == '__main__':
    main()
