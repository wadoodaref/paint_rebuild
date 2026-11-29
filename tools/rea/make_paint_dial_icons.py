r"""Extract UI glyphs from the installed Microsoft Paint package on this PC.

REA found no icon groups in Paint's DLLs; the real glyphs are PNG assets in
Assets\Dial of Microsoft.MSPaint 6.2410. They are copied here as read-only
evidence (this is an older Paint version than the 11.2609 vendored bundle),
tinted from source white to the shell's dark icon colour, and rendered at the
exact sizes the shell uses so GDI never stretches them.
"""
from pathlib import Path
from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[2]
SOURCE = Path(
    r'C:\Program Files\WindowsApps\Microsoft.MSPaint_6.2410.13017.0_x64__8wekyb3d8bbwe'
    r'\Assets\Dial'
)
EVIDENCE = ROOT / 'reference' / 'mspaint-6.2410' / 'Dial'
OUT = ROOT / 'assets' / 'icons'
SIZES = (16, 18, 20, 24)

# output name -> source asset (all from the real MS Paint Dial folder)
MAP = {
    'ms_undo': 'Undo.png',
    'ms_palette': 'ColorPalette.png',
    'ms_opacity': 'Opacity.png',
    'ms_size': 'Thickness.png',
    'ms_tolerance': 'Tolerance.png',
    'ms_zoom': 'Zview.png',
    'ms_rotate': 'Rotate.png',
    'ms_flip_h': 'RotateHorizontally.png',
    'ms_flip_v': 'RotateVertically.png',
    'ms_rotate_x': 'RotateX.PNG',
    'ms_rotate_y': 'RotateY.PNG',
}


def tint(src: Image.Image, rgb=(50, 50, 50)) -> Image.Image:
    im = src.convert('RGBA')
    out = Image.new('RGBA', im.size, rgb + (0,))
    out.putalpha(im.getchannel('A'))
    return out


def emit(name: str, source: Image.Image):
    for size in SIZES:
        im = source.convert('RGBA').copy()
        im.thumbnail((size, size), Image.LANCZOS)
        canvas = Image.new('RGBA', (size, size), (0, 0, 0, 0))
        canvas.alpha_composite(im, ((size - im.width) // 2, (size - im.height) // 2))
        canvas.save(OUT / f'{name}_{size}.png')
        if size == 20:
            canvas.save(OUT / f'{name}.png')


def main():
    if not SOURCE.is_dir():
        raise SystemExit(f'MS Paint Dial folder not found: {SOURCE}')
    EVIDENCE.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    for src in SOURCE.iterdir():
        if src.is_file():
            (EVIDENCE / src.name).write_bytes(src.read_bytes())
    for name, asset in MAP.items():
        src = SOURCE / asset
        if src.exists():
            emit(name, tint(Image.open(src)))
            print(f'{name}.png <- {asset}')
    print(f'copied {len(list(SOURCE.iterdir()))} Paint assets to {EVIDENCE}')


if __name__ == '__main__':
    main()
