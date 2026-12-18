#!/usr/bin/env python3
"""Make the image fixtures for imgsmoke (17.6a) in programs/tests/. Needs Pillow."""
import math, os, random
from PIL import Image, ImageChops, ImageDraw, ImageFilter

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")

def small():
    im = Image.new("RGB", (64, 48))
    d = ImageDraw.Draw(im)
    for x in range(64):
        d.line([(x, 0), (x, 47)], fill=(x * 4, 255 - x * 4, 128))
    d.rectangle([8, 8, 31, 39], fill=(220, 30, 30))
    d.ellipse([34, 12, 58, 36], fill=(30, 30, 220))
    return im

def big():
    random.seed(1)
    w, h = 800, 600
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = (int(127 + 120 * math.sin(x / 90.0)),
                        int(127 + 120 * math.sin(y / 70.0 + x / 200.0)),
                        int(127 + 120 * math.cos((x + y) / 110.0)))
    d = ImageDraw.Draw(im)
    for _ in range(40):
        x, y, r = random.randrange(w), random.randrange(h), random.randrange(15, 70)
        d.ellipse([x - r, y - r, x + r, y + r], fill=tuple(random.randrange(256) for _ in range(3)))
    im = im.filter(ImageFilter.GaussianBlur(2))
    # Film grain, so the JPEG has real entropy to decode (about 80 KB).
    grain = Image.frombytes("L", (w, h), bytes(random.randrange(100, 156) for _ in range(w * h)))
    return ImageChops.add(im, Image.merge("RGB", (grain, grain, grain)), 1, -128)

s = small()
s.quantize(32).save(os.path.join(out, "img.png"), optimize=True)
s.save(os.path.join(out, "img.jpg"), quality=75, progressive=False)
s.save(os.path.join(out, "imgp.jpg"), quality=75, progressive=True)
s.quantize(32).save(os.path.join(out, "img.gif"))
s.save(os.path.join(out, "img.bmp"))
big().save(os.path.join(out, "big.jpg"), quality=60, optimize=True)
