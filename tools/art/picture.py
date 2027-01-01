"""A map picker picture from a 960 x 544 screenshot: 2:1 crop, 1024 x 512, raw RGBA for tools/preview/mkpic.   usage: picture.py shot.png out.rgba [top]
   With 'card' as the last word it makes a portrait for tools/art/cards.py instead: picture.py shot.png art/cards/x.png centre card"""
import sys
from PIL import Image, ImageEnhance, ImageFilter
im = Image.open(sys.argv[1]).convert('RGB'); w, h = im.size; at = float(sys.argv[3]) if len(sys.argv) > 3 else .5
if sys.argv[-1] == 'card':
    cw = h * 9 // 16; x = int((w - cw) * at); im = im.crop((x, 0, x + cw, h)).resize((244, 416), Image.LANCZOS)
    soft = im.filter(ImageFilter.GaussianBlur(5)); im = Image.blend(im, Image.eval(soft, lambda v: min(255, int(v * 1.12))), .18)
    ImageEnhance.Contrast(im.filter(ImageFilter.UnsharpMask(2, 60, 2))).enhance(1.14).save(sys.argv[2])
else:
    k = w // 2; t = int((h - k) * at); open(sys.argv[2], 'wb').write(im.crop((0, t, w, t + k)).resize((1024, 512), Image.LANCZOS).convert('RGBA').tobytes())
