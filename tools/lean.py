# The rooms as last drawn by work.py, seen leaning to the right: lean.py GAME out room...  Also says which have wrong pixels from home.
import sys
from PIL import Image, ImageDraw
g, out, rooms = sys.argv[1], sys.argv[2], sys.argv[3:]; W = 1960; x = y = h = 0; s = Image.new("RGB", (W, 6000))
for r in rooms:
    i = Image.open(f"output/{g}/work/w{int(r):03d}_right.png").convert("RGB"); i = i.resize((i.width // 2, i.height // 2)) if i.height > 800 else i; ImageDraw.Draw(i).text((4, 4), r, fill=(255, 255, 0), stroke_width=2, stroke_fill=(0, 0, 0))
    if x and x + i.width > W: x = 0; y += h + 4; h = 0
    s.paste(i, (x, y)); x += i.width + 4; h = max(h, i.height)
s.crop((0, 0, W, y + h)).save(out)
