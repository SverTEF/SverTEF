# SverTEF fix 01: big clock - station name / RDS no longer flicker every second
import io, sys

p = 'source/src/extras.cpp'
s = io.open(p, encoding='utf-8').read()
miss = []

def rep(old, new, soft=False):
    global s
    if new in s:
        print('skip:', old[:50])
    elif old in s:
        s = s.replace(old, new, 1)
        print('ok  :', old[:50])
    elif soft:
        print('soft miss (ignored):', old[:50])
    else:
        miss.append(old[:70])

rep('bcOldTopR, bcOldStation;',
    'bcOldTopR, bcOldStation, bcOldL2;')

rep(r'    bcOldStation = "\x01";',
    r'    bcOldStation = "\x01";' + '\n' + r'    bcOldL2 = "\x01";')

rep('if (l1 + "|" + l2 != bcOldStation) {',
    'if (l1 != bcOldStation) {')

rep('bcOldStation = l1 + "|" + l2;',
    'bcOldStation = l1;')

rep('tft.fillRect(0, 172, 320, 68, BackgroundColor);',
    'tft.fillRect(0, 172, 320, 36, BackgroundColor);')

rep('tftPrint(ACENTER, l2, 160, 212, SecondaryColor, SecondaryColorSmooth, 16);',
    '}\n  if (l2 != bcOldL2) {\n    bcOldL2 = l2;\n'
    '    tft.fillRect(0, 208, 320, 32, BackgroundColor);\n'
    '    tftPrint(ACENTER, l2, 160, 212, SecondaryColor, SecondaryColorSmooth, 16);')

rep('String(lev / 10) + "." + String(lev % 10)',
    'String(lev / 10)', soft=True)

if miss:
    print('FIX MISS:')
    for m in miss: print(' ', m)
    sys.exit(1)

io.open(p, 'w', encoding='utf-8').write(s)
print('fix 01 applied')
