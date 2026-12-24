# Room pictures with a coordinate grid, for writing room files: grid.py GAME out scale room...
import sys
from PIL import Image, ImageDraw
import glob
g, out, sc, rooms = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4:]
ims = []
for r in rooms:
    f = f"output/{g}/room{int(r):03d}_clean.png"
    im = Image.open(f).convert("RGB"); w, h = im.size
    im = im.resize((w * sc, h * sc), Image.NEAREST); d = ImageDraw.Draw(im)
    for x in range(0, w, 20): d.line([(x * sc, 0), (x * sc, h * sc)], fill=(255, 0, 255) if x % 100 == 0 else (110, 110, 110)); d.text((x * sc + 2, 0), str(x), fill=(255, 255, 0))
    for y in range(0, h, 20): d.line([(0, y * sc), (w * sc, y * sc)], fill=(255, 0, 255) if y % 100 == 0 else (110, 110, 110)); d.text((2, y * sc + 1), str(y), fill=(0, 255, 255))
    d.text((40, 14), f"ROOM {r}  {w}x{h}", fill=(255, 255, 255)); ims.append(im)
cols = 1 if max(i.width for i in ims) > 1000 else 2
rowsz = [ims[i:i + cols] for i in range(0, len(ims), cols)]
W = max(sum(i.width + 6 for i in r) for r in rowsz); H = sum(max(i.height for i in r) + 6 for r in rowsz)
s = Image.new("RGB", (W, H)); y = 0
for r in rowsz:
    x = 0
    for i in r: s.paste(i, (x, y)); x += i.width + 6
    y += max(i.height for i in r) + 6
s.save(out)
