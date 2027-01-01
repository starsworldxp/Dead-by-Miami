"""The map picker's one picture: every card, name and prompt on a single 1024 x 1024 sheet.   usage: cards.py out.rgba [preview.png]
   The places of things here are repeated in src/extras.h (menuDraw); change both together."""
import sys, os
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageEnhance
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../art/')
F = lambda s, b=1: ImageFont.truetype(R + 'fonts/BarlowCondensed-%s.ttf' % ('Bold' if b else 'SemiBold'), s)
ORDER = ['miami', 'yacht', 'splash_street', 'frostline', 'skyline', 'ice_rink', 'neon_alley', 'zombie', 'emberton', 'terminus', 'dustwater', 'derrick', 'festival', 'trampoline', 'cats', 'roller', 'toys', 'candy', 'pinball']
CW, CH, AH = 94, 210, 162; INK, LIGHT, ORANGE, LINE = (17, 22, 27), (236, 236, 230), (240, 142, 62), (70, 80, 88)
sheet = Image.new('RGB', (1024, 1024), INK); d = ImageDraw.Draw(sheet)
for i, k in enumerate(ORDER):
    x, y = i % 10 * 96 + 1, i // 10 * 212 + 1; art = Image.open(R + 'cards/%s.png' % k).convert('RGB'); w, h = art.size; want = (CW - 6) / AH
    if w / h > want: q = h * want; art = art.crop((int((w - q) / 2), 0, int((w + q) / 2), h))
    else: q = w / want; art = art.crop((0, int((h - q) * .45), w, int((h - q) * .45 + q)))
    art = art.resize((CW - 6, AH), Image.LANCZOS).filter(ImageFilter.UnsharpMask(1, 60, 2))
    s = 4; c = Image.new('RGB', (CW * s, CH * s), INK); q = ImageDraw.Draw(c); n = 9 * s; W, H = CW * s - 1, CH * s - 1; out = [(0, 0), (W - n, 0), (W, n), (W, H), (n, H), (0, H - n)]
    q.polygon(out, fill=(30, 37, 43)); q.line(out + [out[0]], fill=LINE, width=s + 2); q.rectangle((2 * s, (AH + 5) * s, W - 2 * s, H - 3 * s), fill=(20, 26, 31)); q.polygon([(2 * s, (AH + 5) * s), (34 * s, (AH + 5) * s), (28 * s, (AH + 9) * s), (2 * s, (AH + 9) * s)], fill=ORANGE)
    c = c.resize((CW, CH), Image.LANCZOS); c.paste(art, (3, 3)); q = ImageDraw.Draw(c); q.text((7, AH + 8), '%02d' % (i + 1), font=F(17), fill=ORANGE)
    name = k.replace('_', ' ').upper(); size = 18
    while F(size).getlength(name) > CW - 13: size -= 1
    q.text((7, CH - 6), name, font=F(size), fill=LIGHT, anchor='ls'); sheet.paste(c, (x, y))
def big(x, y, s, size, fill, b=1): d.text((x, y), s, font=F(size, b), fill=fill, anchor='ls'); return F(size, b).getlength(s)
for i, k in enumerate(ORDER): big(i % 4 * 256 + 4, 428 + i // 4 * 44 + 36, k.replace('_', ' ').upper(), 42, LIGHT)                   # 4 across, 44 apart
big(4, 690, 'MIAMI BY DEAD', 46, LIGHT); big(300, 688, 'SELECT YOUR MAP', 30, ORANGE, 0)                                             # y 650-700
def keycap(x, y, w, s): d.rounded_rectangle((x, y, x + w, y + 32), 8, fill=(52, 62, 70), outline=(150, 160, 168), width=2); d.text((x + w / 2, y + 16), s, font=F(23), fill=LIGHT, anchor='mm')
x = 4; x += big(x, 736, 'PRESS', 30, LIGHT) + 10; keycap(x, 710, 74, 'START'); x += 84; x += big(x, 736, 'OR', 30, LIGHT) + 10        # y 704-748
d.ellipse((x, 709, x + 34, 743), fill=(40, 48, 55), outline=(150, 160, 168), width=2); d.line((x + 11, 720, x + 23, 732), fill=(120, 168, 232), width=4); d.line((x + 23, 720, x + 11, 732), fill=(120, 168, 232), width=4); x += 44; print('prompt is', x + big(x, 736, 'TO PLAY', 30, LIGHT), 'wide')
big(404, 736, 'LOADING...', 30, ORANGE); big(604, 733, 'BEST ROUND', 24, (160, 168, 174), 0); big(744, 733, 'NOT PLAYED YET', 24, (110, 118, 124), 0)
for i in range(10): d.text((i * 28 + 14, 784), str(i), font=F(36), fill=LIGHT, anchor='ms')                                         # y 752-792, 28 apart
d.rectangle((1016, 1016, 1023, 1023), fill=(255, 255, 255))                                                                           # a white spot for plain colour
open(sys.argv[1], 'wb').write(sheet.convert('RGBA').tobytes())
if len(sys.argv) > 2: sheet.save(sys.argv[2])
