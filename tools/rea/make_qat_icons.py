"""Build crisp, exact-size Quick Access icons from Microsoft source assets.

REA found no RT_GROUP_ICON resources in the vendored Paint 11 DLLs or the
installed PaintStudio DLLs (only version/manifest data and cursors). Genuine
source glyphs available here:
  * reference/paint-11.2609.441.0/ui-assets/*.svg  (already rendered exactly)
  * installed Microsoft.MSPaint 6.2410 Assets/Dial/Undo.png (real Paint icon)
  * word_rebuild_v2/assets/word_icons/{cut,copy,paste}.png (owner permission)
All output PNGs are rendered at the exact size the shell draws (16/18/20/24)
with transparent padding, so GDI never has to stretch them.
"""
from pathlib import Path
from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'assets' / 'icons'
SIZES = (16, 18, 20, 24)
PAINT_UNDO = Path(
    r'C:\Program Files\WindowsApps\Microsoft.MSPaint_6.2410.13017.0_x64__8wekyb3d8bbwe'
    r'\Assets\Dial\Undo.png'
)
WORD_ICONS = Path(r'G:\PROJECTS\word_rebuild_v2\assets\word_icons')
EVIDENCE = ROOT / 'reference' / 'mspaint-6.2410'


def fit(src: Image.Image, size: int) -> Image.Image:
    im = src.convert('RGBA').copy()
    im.thumbnail((size, size), Image.LANCZOS)
    canvas = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    canvas.alpha_composite(im, ((size - im.width) // 2, (size - im.height) // 2))
    return canvas


def emit(name: str, source: Image.Image):
    for size in SIZES:
        fitted = fit(source, size)
        fitted.save(OUT / f'{name}_{size}.png')
        if size == 20:
            fitted.save(OUT / f'{name}.png')


def tint(source: Image.Image, rgb=(50, 50, 50)) -> Image.Image:
    """Keep the source glyph's alpha but use the shell's dark icon colour."""
    im = source.convert('RGBA')
    alpha = im.getchannel('A')
    out = Image.new('RGBA', im.size, rgb + (0,))
    out.putalpha(alpha)
    return out


def gray(source: Image.Image) -> Image.Image:
    im = source.convert('RGBA')
    g = ImageOps.grayscale(im.convert('RGB')).convert('RGBA')
    alpha = im.getchannel('A').point(lambda a: a * 45 // 100)
    g.putalpha(alpha)
    return g


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    if PAINT_UNDO.exists():
        EVIDENCE.mkdir(parents=True, exist_ok=True)
        undo = Image.open(PAINT_UNDO)
        undo.save(EVIDENCE / 'Undo.png')
        emit('ms_undo', tint(undo))
        emit('ms_redo', tint(ImageOps.mirror(undo.convert('RGBA'))))
        emit('ms_undo_disabled', gray(tint(undo)))
        emit('ms_redo_disabled', gray(tint(ImageOps.mirror(undo.convert('RGBA')))))
        print('undo/redo: genuine Microsoft Paint 6.2410 asset')
    else:
        print('undo/redo: Paint asset missing, keeping existing QAT icons')

    for name in ('cut', 'copy', 'paste'):
        p = WORD_ICONS / f'{name}.png'
        if p.exists():
            emit(f'office_{name}', Image.open(p))
            print(f'office_{name}: Microsoft Word 16 asset')
    print('exact-size QAT icons written')


if __name__ == '__main__':
    main()
