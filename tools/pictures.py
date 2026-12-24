"""All rooms' own pictures with numbers: python tools/pictures.py GAME out.png [cols] [rooms...]   (needs check_game.py run before)"""
import sys, glob, re
from PIL import Image, ImageDraw
g, out = sys.argv[1:3]; cols = int(sys.argv[3]) if len(sys.argv) > 3 else 8; want = set(map(int, sys.argv[4:]))
ims = []
for f in sorted(glob.glob(f"output/{g}/room*_clean.png")):
    n = int(re.search(r"room(\d+)_clean", f)[1])
    if want and n not in want: continue
    im = Image.open(f).convert("RGB"); W = 236; im = im.resize((W, max(8, im.height * W // im.width)) if im.width / im.height > 2.3 else (im.width * 104 // im.height, 104))
    ims.append((n, im))
rows = (len(ims) + cols - 1) // cols; sh = Image.new("RGB", (cols * 240, rows * 118), (60, 0, 60)); d = ImageDraw.Draw(sh)
for i, (n, im) in enumerate(ims): x, y = i % cols * 240, i // cols * 118; sh.paste(im, (x, y + 12)); d.text((x + 2, y), str(n), (255, 255, 0))
sh.save(out)
