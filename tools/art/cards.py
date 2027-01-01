"""The map picker's one picture: every card, name and prompt on a single 1024 x 1024 sheet.   usage: cards.py out.rgba [preview.png]
   The places of things here are repeated in src/extras.h (menuDraw); change both together."""
import sys, os
from PIL import Image, ImageDraw, ImageFont, ImageFilter
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../art/')
F = lambda s, b=1: ImageFont.truetype(R + 'fonts/BarlowCondensed-%s.ttf' % ('Bold' if b else 'SemiBold'), s)
# in picker order, and how far down each picture to look (0 top, 1 bottom)
ORDER = [('miami', .72), ('yacht', 1), ('splash_street', .8), ('frostline', .35), ('last_signal', .3), ('skyline', .3), ('ice_rink', .35), ('neon_alley', .5), ('zombie', .45), ('emberton', .4),
         ('terminus', .55), ('dustwater', .35), ('derrick', .2), ('festival', .4), ('trampoline', .5), ('cats', .5), ('roller', .5), ('toys', .5), ('candy', .3), ('pinball', .55)]
CW = 94; INK, LIGHT, ORANGE, LINE = (17, 22, 27), (236, 236, 230), (240, 142, 62), (84, 96, 106)
sheet = Image.new('RGB', (1024, 1024), INK); d = ImageDraw.Draw(sheet)
for i, (k, at) in enumerate(ORDER):                                                                                                   # cards: 94 square, 96 apart, two rows from the top
    x, y = i % 10 * 96 + 1, i // 10 * 96 + 1; f = R + 'cards/%s.png' % k
    if not os.path.exists(f): print('no picture for', k); continue
    s = 4; art = Image.open(f).convert('RGB'); w, h = art.size; q = min(w, h); l, t = int((w - q) / 2), int((h - q) * at)
    art = art.crop((l, t, l + q, t + q)).resize((CW * s, CW * s), Image.LANCZOS)
    fade = Image.new('L', (1, CW * s)); [fade.putpixel((0, v), int(235 * min(1, max(0, (v / s - 56) / 26)))) for v in range(CW * s)]
    art.paste(Image.new('RGB', art.size, INK), (0, 0), fade.resize(art.size))
    c = Image.new('RGB', art.size, INK); m = Image.new('L', art.size, 0); W = CW * s - 1; n = 8 * s; out = [(0, 0), (W - n, 0), (W, n), (W, W), (n, W), (0, W - n)]
    ImageDraw.Draw(m).polygon(out, fill=255); c.paste(art, (0, 0), m); p = ImageDraw.Draw(c); p.line(out + [out[0]], fill=LINE, width=s + 2)
    p.polygon([(s, s), (25 * s, s), (19 * s, 18 * s), (s, 18 * s)], fill=ORANGE)
    c = c.resize((CW, CW), Image.LANCZOS).filter(ImageFilter.UnsharpMask(1, 50, 2)); p = ImageDraw.Draw(c)
    p.text((3, 15), '%02d' % (i + 1), font=F(16), fill=INK, anchor='ls'); name = k.replace('_', ' ').upper(); z = 17
    while F(z).getlength(name) > CW - 10: z -= 1
    p.text((CW / 2, CW - 6), name, font=F(z), fill=LIGHT, anchor='ms'); sheet.paste(c, (x, y))
d.rectangle((0, 193, 1023, 1023), fill=(0, 0, 0))                                                                                     # words sit on black and are added to what is behind them
def big(x, y, s, size, fill, b=1): d.text((x, y), s, font=F(size, b), fill=fill, anchor='ls'); return F(size, b).getlength(s)
for i, (k, _) in enumerate(ORDER): d.text((i % 3 * 340 + 168, 200 + i // 3 * 62 + 48), k.replace('_', ' ').upper(), font=F(56), fill=LIGHT, anchor='ms')      # names: 3 across, 340 x 62 each, y 200-634
big(4, 690, 'MIAMI BY DEAD', 46, LIGHT); big(300, 688, 'SELECT YOUR MAP', 30, ORANGE, 0)                                             # y 650-700
def keycap(x, y, w, s): d.rounded_rectangle((x, y, x + w, y + 32), 8, fill=(52, 62, 70), outline=(150, 160, 168), width=2); d.text((x + w / 2, y + 16), s, font=F(23), fill=LIGHT, anchor='mm')
x = 4; x += big(x, 736, 'PRESS', 30, LIGHT) + 10; keycap(x, 710, 74, 'START'); x += 84; x += big(x, 736, 'OR', 30, LIGHT) + 10        # y 704-748
d.ellipse((x, 709, x + 34, 743), fill=(40, 48, 55), outline=(150, 160, 168), width=2); d.line((x + 11, 720, x + 23, 732), fill=(120, 168, 232), width=4); d.line((x + 23, 720, x + 11, 732), fill=(120, 168, 232), width=4); x += 44; print('prompt is', x + big(x, 736, 'TO PLAY', 30, LIGHT), 'wide')
big(404, 736, 'LOADING...', 30, ORANGE); big(604, 733, 'BEST ROUND', 24, (160, 168, 174), 0); big(744, 733, 'NOT PLAYED YET', 24, (110, 118, 124), 0)
for i in range(10): d.text((i * 28 + 14, 784), str(i), font=F(36), fill=LIGHT, anchor='ms')                                         # y 752-792, 28 apart
d.rectangle((1016, 1016, 1023, 1023), fill=(255, 255, 255))                                                                           # a white spot for plain colour
open(sys.argv[1], 'wb').write(sheet.convert('RGBA').tobytes())
if len(sys.argv) > 2: sheet.save(sys.argv[2])
