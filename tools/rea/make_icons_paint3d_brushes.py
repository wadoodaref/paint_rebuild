"""Cut the coloured brush-panel icons out of a Paint 3D screenshot (zoom of its right sidebar).

Usage: python make_icons_paint3d_brushes.py <zoom.jpg>
The zoom must cover Paint 3D's 5x2 brush grid (Marker, Calligraphy pen, Oil brush, Watercolor,
Pixel pen / Pencil, Eraser, Crayon, Spray can, Fill). Writes assets/icons/p3d_<name>.png (32 px)
and p3d_<name>_24.png with the sidebar background made transparent.
Paint 3D's ribbon icons are plain white outlines; only this sidebar is coloured.
"""
import sys
from collections import deque
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parents[2] / 'assets' / 'icons'
NAMES = [['marker', 'calligraphy', 'oil', 'watercolor', 'pixelpen'],
         ['pencil', 'eraser', 'crayon', 'spray', 'fill']]
COLS = [38, 94, 148, 202, 257]   # centre x of each column in the 291x136 zoom
ROWS = [34, 106]
HALF = 25


def cut(img: Image.Image, cx: int, cy: int) -> Image.Image:
    box = img.crop((cx - HALF, cy - HALF, cx + HALF, cy + HALF)).convert('RGBA')
    px = box.load()
    w, h = box.size
    bg = px[0, 0][:3]
    def near(p):
        return sum(abs(p[i] - bg[i]) for i in range(3)) < 40
    seen = [[False] * w for _ in range(h)]
    q = deque()
    for x in range(w):
        q.append((x, 0)); q.append((x, h - 1))
    for y in range(h):
        q.append((0, y)); q.append((w - 1, y))
    while q:
        x, y = q.popleft()
        if x < 0 or y < 0 or x >= w or y >= h or seen[y][x] or not near(px[x, y]):
            continue
        seen[y][x] = True
        px[x, y] = (0, 0, 0, 0)
        q.extend(((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)))
    bbox = box.getbbox()
    return box.crop(bbox) if bbox else box


def square(icon: Image.Image, size: int) -> Image.Image:
    icon = icon.copy()
    icon.thumbnail((size, size), Image.LANCZOS)
    out = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    out.paste(icon, ((size - icon.width) // 2, (size - icon.height) // 2), icon)
    return out


def main(path):
    img = Image.open(path).convert('RGB')
    for r, row in enumerate(NAMES):
        for c, name in enumerate(row):
            icon = cut(img, COLS[c], ROWS[r])
            square(icon, 32).save(OUT / f'p3d_{name}.png')
            square(icon, 24).save(OUT / f'p3d_{name}_24.png')
            print(name, icon.size)


if __name__ == '__main__':
    main(sys.argv[1])
