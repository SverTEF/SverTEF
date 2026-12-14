# Generates TFT_eSPI smooth fonts (VLW, as C arrays) from TrueType fonts.
# The glyph set and the header metrics (ascent/descent) are copied from the
# firmware's original FONT16/FONT28 so layouts, space width and line height stay
# the same. Code points the TTF does not have are copied from the original font.
import re, sys
from PIL import Image, ImageDraw, ImageFont
from fontTools.ttLib import TTFont

def load_vlw(path, name):
    s = open(path, encoding='utf-8', errors='ignore').read()
    i = s.index('const uint8_t ' + name + '[]'); j = s.index('};', i)
    b = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})', s[i:j]))
    hdr = [int.from_bytes(b[k*4:k*4+4], 'big', signed=True) for k in range(6)]
    gc = hdr[0]; off = 24 + gc * 28; glyphs = []
    for k in range(gc):
        r = b[24 + k*28: 52 + k*28]
        v = [int.from_bytes(r[m*4:m*4+4], 'big', signed=True) for m in range(7)]
        cp, h, w, xa, dy, dx = v[:6]
        glyphs.append((cp, w, h, xa, dy, dx, b[off: off + w*h])); off += w*h
    return hdr, glyphs

def max_descent(glyphs):
    md = 0
    for cp, w, h, xa, dy, dx, bm in glyphs:
        if ((0x20 < cp < 0xA0) and cp != 0x7F) or cp > 0xFF:
            md = max(md, h - dy)
    return md

def render(ttf, size, orig_path, orig_name, wght=None, track=0, emb=0, keep=None):
    # wght: one value for a weight-only variable font, or a list with a value
    # for every axis in the font's order (e.g. [wdth, wght]).
    # keep: optional function(codepoint) -> bool to build a smaller glyph set.
    hdr, og = load_vlw(orig_path, orig_name)
    if keep is not None:
        og = [g for g in og if keep(g[0])]
    ascent, descent = hdr[4], hdr[5]
    lim_desc = max_descent(og)
    f = ImageFont.truetype(ttf, size)
    if wght is not None:
        try: f.set_variation_by_axes(wght if isinstance(wght, (list, tuple)) else [wght])
        except Exception as e: print('variation failed', e)
    cmap = TTFont(ttf).getBestCmap()
    out = []; fallback = []
    for cp, ow, oh, oxa, ody, odx, obm in og:
        if cp not in cmap:
            out.append((cp, ow, oh, oxa, ody, odx, obm)); fallback.append(cp); continue
        ch = chr(cp)
        l, t, r, bt = f.getbbox(ch, anchor='ls')
        xa = int(round(f.getlength(ch))) + track
        if r <= l or bt <= t:
            out.append((cp, 0, 0, xa, 0, 0, b'')); continue
        w, h = r - l, bt - t
        im = Image.new('L', (w, h), 0)
        ImageDraw.Draw(im).text((-l, -t), ch, font=f, fill=255, anchor='ls')
        if emb:   # slight emboldening: max of the bitmap and a 1px right shift scaled
            im2 = Image.new('L', (w + 1, h), 0); im2.paste(im, (0, 0))
            sh = Image.new('L', (w + 1, h), 0); sh.paste(im, (1, 0))
            px1, px2 = im2.load(), sh.load()
            for y in range(h):
                for x in range(w + 1):
                    px1[x, y] = max(px1[x, y], px2[x, y] * emb // 100)
            im = im2; w += 1
        dy = -t; dx = l
        # keep within the original's descent so the line height does not change
        if h - dy > lim_desc:
            h = dy + lim_desc
            im = im.crop((0, 0, w, h))
        # trim empty rows/cols
        bb = im.getbbox()
        if bb is None:
            out.append((cp, 0, 0, xa, 0, 0, b'')); continue
        x0, y0, x1, y1 = bb
        im = im.crop(bb); dx += x0; dy -= y0; w, h = x1 - x0, y1 - y0
        out.append((cp, w, h, xa, dy, dx, im.tobytes()))
    return hdr, out, fallback

def to_bytes(hdr, glyphs):
    b = bytearray()
    for v in [len(glyphs), hdr[1], hdr[2], hdr[3], hdr[4], hdr[5]]:
        b += int(v).to_bytes(4, 'big', signed=True)
    for cp, w, h, xa, dy, dx, bm in glyphs:
        for v in (cp, h, w, xa, dy, dx, 0):
            b += int(v).to_bytes(4, 'big', signed=True)
    for g in glyphs: b += g[6]
    return bytes(b)

def c_array(name, data):
    lines = ['const uint8_t %s[] PROGMEM = {' % name]
    for i in range(0, len(data), 16):
        lines.append('  ' + ', '.join('0x%02X' % x for x in data[i:i+16]) + ',')
    lines.append('};')
    return '\n'.join(lines) + '\n'

def advances(glyphs):
    return {g[0]: g[3] for g in glyphs}
