# SverTEF MOD v1.4: extra fonts for the big frequency (src/FREQFONTX.h).
# usage: python3 make_freqfont.py <google-fonts ofl directory> [preview.png]
#
# Same layout as the original FREQFONT0..4: 11 glyphs ('.', '0'..'9'), every
# digit 31 px wide (tabular, so the number does not jump while tuning), '.'
# 16 px, digits about 49 px high on the baseline; header (size, ascent,
# descent) copied from FREQFONT0, so ShowFreq() places them like the others.
# "LCD" is drawn here (7 segments, slanted), with the unlit segments kept as a
# faint shadow like on a real LCD; the rest come from TrueType fonts (SIL Open
# Font License 1.1, see docs/fonts).
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw, ImageFont
from vlwgen import load_vlw, to_bytes, c_array

SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src')
CELL, DOT, H, MAXW = 31, 16, 49, 29
CHARS = '.0123456789'

def place(cp, im, adv):
    """im: L image of the glyph ink; centred in the advance, sits on the baseline"""
    bb = im.getbbox()
    if bb is None:
        return (cp, 0, 0, adv, 0, 0, b'')
    im = im.crop(bb)
    w, h = im.size
    return (cp, w, h, adv, h, (adv - w) // 2, im.tobytes())

def ttf_glyphs(path, axes=None, track=0, hscale=1.0):
    def font(sz):
        f = ImageFont.truetype(path, sz)
        if axes is not None:
            f.set_variation_by_axes(axes if isinstance(axes, (list, tuple)) else [axes])
        return f
    def ink(f, ch):
        l, t, r, b = f.getbbox(ch, anchor='ls')
        im = Image.new('L', (r - l + 4, b - t + 4), 0)
        ImageDraw.Draw(im).text((2 - l, 2 - t), ch, font=f, fill=255, anchor='ls')
        if hscale != 1.0:
            im = im.resize((max(1, round(im.width * hscale)), im.height), Image.LANCZOS)
        return im
    # size: tallest digit = H, unless the widest digit would be wider than MAXW
    sz = 40
    for s in range(30, 160):
        f = font(s)
        hs = max(ink(f, c).getbbox()[3] - ink(f, c).getbbox()[1] for c in '0123456789')
        ws = max(ink(f, c).getbbox()[2] - ink(f, c).getbbox()[0] for c in '0123456789')
        if hs > H or ws > MAXW:
            break
        sz = s
    f = font(sz)
    out = []
    for c in CHARS:
        im = ink(f, c)
        if c == '.':
            out.append(place(ord(c), im, DOT))
        else:
            out.append(place(ord(c), im, CELL))
    return out, sz

# ---- LCD: 7 segments, slanted ------------------------------------------------
SEG7 = {'0': 'abcdef', '1': 'bc', '2': 'abged', '3': 'abgcd', '4': 'fgbc', '5': 'afgcd',
        '6': 'afgedc', '7': 'abc', '8': 'abcdefg', '9': 'abcdfg'}

def lcd_glyphs(ghost=40, slant=0.12, t=6.0, gap=1.1):
    S = 8                                     # supersampling
    W, Hh = 28, H
    out = []
    def seg_poly(name):
        # segment polygons in a W x H box (y down), stroke t, hexagonal ends
        x0, x1, y0, ym, y1 = 0.0, W, 0.0, Hh / 2.0, Hh
        h = t / 2.0
        g = gap
        if name in 'agd':
            y = {'a': y0 + h, 'g': ym, 'd': y1 - h}[name]
            xa, xb = x0 + g + h, x1 - g - h
            return [(xa - h, y), (xa, y - h), (xb, y - h), (xb + h, y), (xb, y + h), (xa, y + h)]
        x = x0 + h if name in 'fe' else x1 - h
        ya, yb = (y0 + g + h, ym - g) if name in 'fb' else (ym + g, y1 - g - h)
        return [(x, ya - h), (x + h, ya), (x + h, yb - h), (x, yb), (x - h, yb - h), (x - h, ya)]
    def draw(ch):
        im = Image.new('L', ((W + 12) * S, (Hh + 2) * S), 0)
        d = ImageDraw.Draw(im)
        for sname in 'abcdefg':
            on = sname in SEG7[ch]
            pts = [((x + (Hh - y) * slant + 2) * S, (y + 1) * S) for x, y in seg_poly(sname)]
            d.polygon(pts, fill=255 if on else ghost)
        return im.resize((W + 12, Hh + 2), Image.LANCZOS)
    for c in CHARS:
        if c == '.':
            im = Image.new('L', (12 * S, 12 * S), 0)
            ImageDraw.Draw(im).rectangle([2 * S, 4 * S, 8 * S, 10 * S], fill=255)
            out.append(place(ord(c), im.resize((12, 12), Image.LANCZOS), DOT))
        else:
            out.append(place(ord(c), draw(c), CELL))
    return out

FONTS = [  # array name, label shown in the menu, how to make it, credit
    ('FREQFONT5', 'LCD', ('lcd',), 'drawn by tools/fontgen/make_freqfont.py'),
    ('FREQFONT6', 'Nixie', ('ttf', 'nixieone/NixieOne-Regular.ttf', None, 0, 1.0), 'Nixie One (c) Jovanny Lemonad'),
    ('FREQFONT7', 'Pixel', ('ttf', 'vt323/VT323-Regular.ttf', None, 0, 1.0), 'VT323 (c) The VT323 Project Authors'),
    ('FREQFONT8', 'Matrix', ('ttf', 'doto/Doto[ROND,wght].ttf', [0, 900], 0, 1.0), 'Doto (c) The Doto Project Authors'),
    ('FREQFONT9', 'Tech', ('ttf', 'sharetechmono/ShareTechMono-Regular.ttf', None, 0, 1.0), 'Share Tech Mono (c) Carrois Type Design, Ralph du Carrois'),
    ('FREQFONT10', 'Sport', ('ttf', 'chakrapetch/ChakraPetch-BoldItalic.ttf', None, 0, 0.85), 'Chakra Petch (c) The Chakra Petch Project Authors'),
]

def build(G):
    hdr, _ = load_vlw(os.path.join(SRC, 'FREQFONT.h'), 'FREQFONT0')
    res = []
    for name, label, how, credit in FONTS:
        if how[0] == 'lcd':
            gl = lcd_glyphs()
        else:
            gl, sz = ttf_glyphs(G + how[1], how[2], how[3], how[4])
        res.append((name, label, credit, to_bytes(hdr, gl), gl))
    return hdr, res

def preview(hdr, res, path):
    # also the originals for comparison
    rows = []
    for k, nm in enumerate(['Classic', 'Roubenstil', 'Motoya', 'Aura2', 'Modern']):
        _, g = load_vlw(os.path.join(SRC, 'FREQFONT.h'), 'FREQFONT%d' % k)
        rows.append((nm, g))
    for name, label, credit, data, gl in res:
        rows.append((label, gl))
    W, RH = 330, 70
    im = Image.new('RGB', (W * 2, RH * ((len(rows) + 1) // 2)), (6, 10, 18))
    fg = (120, 220, 255)
    for i, (label, gl) in enumerate(rows):
        ox, oy = (i % 2) * W, (i // 2) * RH
        g = {chr(x[0]): x for x in gl}
        x = ox + 60; base = oy + 58
        for ch in '101.70':
            cp, w, h, adv, dy, dx, bm = g[ch]
            if w and h:
                gi = Image.frombytes('L', (w, h), bm)
                col = Image.new('RGB', (w, h), fg)
                im.paste(col, (x + dx, base - dy), gi)
            x += adv
        ImageDraw.Draw(im).text((ox + 4, oy + 4), label, fill=(200, 200, 200))
    im.save(path)

if __name__ == '__main__':
    G = sys.argv[1].rstrip('/') + '/'
    hdr, res = build(G)
    if len(sys.argv) > 2:
        preview(hdr, res, sys.argv[2])
    out = ['// SverTEF MOD v1.4: extra frequency fonts, generated by tools/fontgen/make_freqfont.py',
           '// Layout of FREQFONT0..4: \'.\' and \'0\'..\'9\', tabular digits 31 px, \'.\' 16 px.']
    out += ['// %s "%s": %s' % (n, l, c) for n, l, c, _, _ in res]
    out += ['// TrueType fonts: SIL Open Font License 1.1 (docs/fonts).', '#include <pgmspace.h>', '']
    total = 0
    for name, label, credit, data, gl in res:
        total += len(data)
        print(name, label, len(data), 'bytes')
        out.append(c_array(name, data))
    print('total', total)
    open(os.path.join(SRC, 'FREQFONTX.h'), 'w', newline='\n').write('\n'.join(out))
