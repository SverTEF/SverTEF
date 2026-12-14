# SverTEF 1.5.1: drops the CJK glyphs of src/FONT16_CHS.h / src/FONT28_CHS.h that no
# string of the firmware uses (v2.20.12 carries 105 of them, about 113 kB together).
# The other glyphs, their order, the header and the trailer stay as they were; a
# glyph that sets the largest ascent / descent of the font is kept so that the line
# height stays the same.
#   python3 tools/fontgen/subset_chs.py        (from the sketch folder)
import re, struct, glob, os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
SRC = os.path.join(ROOT, 'src')

def used_codepoints():
    used = set()
    files = glob.glob(os.path.join(SRC, '*.cpp')) + glob.glob(os.path.join(SRC, '*.h')) + [os.path.join(ROOT, 'TEF6686_ESP32.ino')]
    for f in files:
        if os.path.basename(f).startswith(('FONT', 'FREQFONT')):
            continue
        used |= set(ord(c) for c in open(f, encoding='utf-8', errors='replace').read())
    return used

def metrics(glyphs):
    asc = max((g[4] for g in glyphs if 0x20 < g[0] < 0x7F or g[0] > 0xA0), default=0)
    desc = max((g[1] - g[4] for g in glyphs if 0x20 < g[0] < 0x7F or g[0] > 0xA0), default=0)
    return asc, desc

def subset(name, used):
    path = os.path.join(SRC, name + '.h')
    text = open(path, encoding='utf-8').read()
    m = re.search(r'(const uint8_t %s\[\] PROGMEM = \{)(.*?)(\};)' % name, text, flags=re.S)
    data = bytes(int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]{2}', m.group(2)))
    n = struct.unpack('>I', data[0:4])[0]
    head = data[4:24]
    glyphs = [struct.unpack('>IIIIiii', data[24 + k * 28:52 + k * 28]) for k in range(n)]
    pos = 24 + n * 28
    bitmaps = []
    for g in glyphs:
        bitmaps.append(data[pos:pos + g[1] * g[2]])
        pos += g[1] * g[2]
    trailer = data[pos:]
    asc, desc = metrics(glyphs)
    want = [g[0] < 0x2E80 or g[0] in used for g in glyphs]
    kept = [g for g, w in zip(glyphs, want) if w]
    ka, kd = metrics(kept)
    for k, g in enumerate(glyphs):           # one glyph with the largest ascent / descent stays
        if ka < asc and g[4] == asc and not want[k]:
            want[k] = True; ka = asc
        if kd < desc and g[1] - g[4] == desc and not want[k]:
            want[k] = True; kd = desc
    keep = [(g, b) for g, b, w in zip(glyphs, bitmaps, want) if w]
    assert metrics([g for g, b in keep]) == (asc, desc)
    out = struct.pack('>I', len(keep)) + head
    out += b''.join(struct.pack('>IIIIiii', *g) for g, b in keep)
    out += b''.join(b for g, b in keep) + trailer
    lines = []
    for k in range(0, len(out), 16):
        lines.append('  ' + ', '.join('0x%02X' % v for v in out[k:k + 16]) + ',')
    text = text[:m.start(2)] + '\n' + '\n'.join(lines) + '\n' + text[m.end(2):]
    open(path, 'w', encoding='utf-8', newline='\n').write(text)
    print('%s: %d -> %d glyphs, %d -> %d bytes' % (name, n, len(keep), len(data), len(out)))

used = used_codepoints()
for name in ('FONT16_CHS', 'FONT28_CHS'):
    subset(name, used)
