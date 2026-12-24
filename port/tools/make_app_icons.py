# SPDX-License-Identifier: MIT
# Copyright (c) 2026 heatmzr
"""App icons from the game's own logo, cut out of your disc.

    make_app_icons.py "path/to/SSX Tricky (USA).iso" [out]   (out: build/app-icons)

The logo is loading.xsh #1 (it has its own transparency); the background is
the orange menu backdrop, fe_1.xsh #3. Writes Android res/ (legacy and
adaptive icons, every density), a 320x180 TV banner and a 1024 preview. The
pictures come from your disc: they stay in build/, never in the repository;
the Quest, phone and TV builds use them when they are there.
"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hdtex_index as H
from PIL import Image, ImageFilter, ImageEnhance
disc = sys.argv[1]
out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build', 'app-icons')
tex = {}
for b, d in H.banks(disc):
    low = b.lower()
    if low.endswith('textures/loading.xsh') or low.endswith('textures/fe_1.xsh'):
        for i, off, fmt, w, h in H.entries(d):
            tex[(os.path.basename(low), i)] = Image.fromarray(H.decode(d, off, fmt, w, h)).convert('RGBA')
sheet = tex[('loading.xsh', 1)]
top = sheet.crop((0, 0, 256, 155))
logo = top.crop(top.getchannel('A').point(lambda v: 255 if v > 40 else 0).getbbox())
logo.putalpha(logo.getchannel('A').point(lambda v: 0 if v < 48 else v))      # DXT noise around it
logo = logo.resize((logo.width * 4, logo.height * 4), Image.LANCZOS)      # 1000x604 master
# backdrop: the orange streaks without the painted black bars, soft
bd = tex[('fe_1.xsh', 3)].crop((0, 40, 256, 216)).convert('RGB')
bd = ImageEnhance.Brightness(bd).enhance(1.08)

def back(w, h, blur):
    s = max(w / bd.width, h / bd.height)
    im = bd.resize((int(bd.width * s) + 1, int(bd.height * s) + 1), Image.LANCZOS)
    im = im.crop(((im.width - w) // 2, (im.height - h) // 2, (im.width - w) // 2 + w, (im.height - h) // 2 + h))
    return im.filter(ImageFilter.GaussianBlur(blur)).convert('RGBA')

def put(canvas, frac, cy=0.5, dx=0.0):
    lw = int(canvas.width * frac); lh = int(lw * logo.height / logo.width)
    l = logo.resize((lw, lh), Image.LANCZOS)
    sh = Image.new('RGBA', l.size, (0, 0, 0, 0)); sh.putalpha(l.getchannel('A').point(lambda v: v * 0.55))
    sh = sh.filter(ImageFilter.GaussianBlur(max(1, lw // 60)))
    x = (canvas.width - lw) // 2 + int(canvas.width * dx); y = int(canvas.height * cy - lh / 2)
    canvas.alpha_composite(sh, (x + max(1, lw // 90), y + max(1, lw // 60)))
    canvas.alpha_composite(l, (x, y))
    return canvas

def rounded(im, r):
    m = Image.new('L', im.size, 0)
    from PIL import ImageDraw
    ImageDraw.Draw(m).rounded_rectangle((0, 0, im.width - 1, im.height - 1), r, fill=255)
    im.putalpha(m); return im

os.makedirs(out, exist_ok=True)
logo.save(os.path.join(out, 'logo_cutout.png'))
dens = {'mdpi': 1, 'hdpi': 1.5, 'xhdpi': 2, 'xxhdpi': 3, 'xxxhdpi': 4}
for k, s in dens.items():
    n = int(48 * s)
    # legacy icon: full square, rounded like a launcher tile
    # the logo as big as it goes (the X's tip may run off the edge): "Tricky"
    # stays readable on small tiles, with a light sharpen after the shrink
    ic = rounded(put(back(n * 4, n * 4, 6), 1.1, 0.52, 0.03), n * 4 // 6).resize((n, n), Image.LANCZOS)
    ic = ic.filter(ImageFilter.UnsharpMask(1, 120, 2))
    os.makedirs(os.path.join(out, 'res', 'mipmap-' + k), exist_ok=True)
    ic.save(os.path.join(out, 'res', 'mipmap-' + k, 'icon.png'))
    # adaptive layers, 108dp; the logo inside the 66dp safe circle
    n2 = int(108 * s)
    os.makedirs(os.path.join(out, 'res', 'drawable-' + k), exist_ok=True)
    back(n2, n2, 3 * s).save(os.path.join(out, 'res', 'drawable-' + k, 'icon_back.png'))
    fg = put(Image.new('RGBA', (n2 * 4, n2 * 4), (0, 0, 0, 0)), 0.7, 0.52, 0.02).resize((n2, n2), Image.LANCZOS)
    fg = fg.filter(ImageFilter.UnsharpMask(1, 100, 2))
    fg.save(os.path.join(out, 'res', 'drawable-' + k, 'icon_fore.png'))
os.makedirs(os.path.join(out, 'res', 'mipmap-anydpi-v26'), exist_ok=True)
open(os.path.join(out, 'res', 'mipmap-anydpi-v26', 'icon.xml'), 'w').write(
    '<?xml version="1.0" encoding="utf-8"?>\n'
    '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
    '    <background android:drawable="@drawable/icon_back"/>\n'
    '    <foreground android:drawable="@drawable/icon_fore"/>\n'
    '</adaptive-icon>\n')
# TV banner 320x180 (xhdpi), and a big preview
put(back(1280, 720, 8), 0.62).resize((320, 180), Image.LANCZOS).save(os.path.join(out, 'banner_320x180.png'))
put(back(1024, 1024, 10), 0.9).save(os.path.join(out, 'icon_1024.png'))
print('ok', logo.size)
