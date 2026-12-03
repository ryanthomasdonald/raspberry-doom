import sys
from PIL import Image, ImageDraw
src, x0, y0, x1, y1, z, out = sys.argv[1], *map(int, sys.argv[2:7]), sys.argv[7]
im = Image.open(src).convert('RGB').crop((x0, y0, x1, y1))
im = im.resize(((x1-x0)*z, (y1-y0)*z), Image.NEAREST)
d = ImageDraw.Draw(im)
for x in range(x0, x1):
    if x % 5 == 0:
        d.line([((x-x0)*z, 0), ((x-x0)*z, im.height)], fill=(0,255,0) if x%10==0 else (0,110,0))
        if x % 10 == 0: d.text(((x-x0)*z+2, 2), str(x), fill=(255,255,255))
for y in range(y0, y1):
    if y % 5 == 0:
        d.line([(0, (y-y0)*z), (im.width, (y-y0)*z)], fill=(0,255,0) if y%10==0 else (0,110,0))
        if y % 10 == 0: d.text((2, (y-y0)*z+2), str(y), fill=(255,255,255))
im.save(out)
