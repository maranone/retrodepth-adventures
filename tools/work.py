# Working sheet for room files: work.py GAME out scale room...   The picture with a grid; red = outlines of what is already a layer
# (automatic), green = of hand-made layers, with their depth; blue = sky. Dark rooms are shown brighter. Runs the viewer first, so it shows the current room files.
import sys, os, subprocess, glob, shutil, concurrent.futures as cf
from PIL import Image, ImageDraw
g, out, sc, rooms = sys.argv[1], sys.argv[2], int(sys.argv[3]), [int(r) for r in sys.argv[4:]]
os.environ["RDS_DEPTH"] = "1"; g.startswith(("gob", "kyra", "sky")) or os.environ.update(RDS_SLOT="1"); d = f"output/{g}/work"; os.makedirs(d, exist_ok=True)
save = glob.glob(f"output/{g}/play_data/*.s01") + glob.glob(f"output/{g}/play_data/*.001")
def one(r):
    os.makedirs(f"{d}/w{r:03d}_data", exist_ok=True); [shutil.copy(f, f"{d}/w{r:03d}_data") for f in save]
    try: p = subprocess.run([os.path.abspath("output/bin/rds_view.exe"), f"gamedata/{g}", *([] if g.startswith(("gob", "kyra", "sky")) else ["--slot", "1"]), "--room", str(r), "--shot", f"{d}/w{r:03d}"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=20, text=True, errors="replace")
    except subprocess.TimeoutExpired: print("room", r, "TIMEOUT"); return
    bad = [l for l in p.stderr.splitlines() if "cannot read" in l]; v = [l for l in p.stdout.splitlines() if l.startswith("VIEW")]
    print(v[0][:110] if v else f"room {r}: nothing", *bad, sep="\n  ")
with cf.ThreadPoolExecutor(8) as x: list(x.map(one, rooms))
ims = []
for r in rooms:
    im = Image.open(f"output/{g}/room{r:03d}_clean.png").convert("RGB"); w, h = im.size; m = max(sorted(v for p in im.resize((64, 64)).getdata() for v in p)[-600], 1); im = im.point(lambda v: min(255, int(255 * (v / m) ** .75))) if m < 110 else im; q = Image.open(f"{d}/w{r:03d}_depth.png").load()
    im = im.resize((w * sc, h * sc), 0); D = ImageDraw.Draw(im)
    G = 20 if h < 400 else 40
    for x in range(0, w, G): D.line([(x * sc, 0), (x * sc, h * sc)], fill=(200, 200, 200) if x % (5 * G) == 0 else (105, 105, 105)); D.text((x * sc + 2, 0), str(x), fill=(255, 255, 0))
    for y in range(0, h, G): D.line([(0, y * sc), (w * sc, y * sc)], fill=(200, 200, 200) if y % (5 * G) == 0 else (105, 105, 105)); D.text((2, y * sc + 1), str(y), fill=(0, 255, 255))
    seen = {}
    for y in range(h):
        for x in range(w):
            a = q[x, y]
            if a[0]: s = seen.setdefault(a[0], [0, 0, 0, a[1]]); s[0] += x; s[1] += y; s[2] += 1
            for X, Y, l in ((x + 1, y, ((x + 1) * sc, y * sc, (x + 1) * sc, (y + 1) * sc)), (x, y + 1, (x * sc, (y + 1) * sc, (x + 1) * sc, (y + 1) * sc))):
                if X < w and Y < h and (q[X, Y][0] != a[0] or (q[X, Y][2] == 255) != (a[2] == 255)):
                    k = {a[2], q[X, Y][2]}; D.line(l, fill=(0, 255, 0) if 2 in k else (255, 0, 0) if 1 in k else (80, 160, 255), width=2)
    for sx, sy, n, t in seen.values():
        if n > 60: D.text((sx / n * sc, sy / n * sc), f"{t / 40:.2f}", fill=(255, 255, 255), stroke_width=2, stroke_fill=(0, 0, 0))
    D.text((44, 14), f"ROOM {r}", fill=(255, 255, 255), stroke_width=2, stroke_fill=(0, 0, 0)); ims.append(im)
W = 1980; rows = [[]]
for i in ims:
    if rows[-1] and sum(k.width + 6 for k in rows[-1]) + i.width > W: rows.append([])
    rows[-1].append(i)
s = Image.new("RGB", (max(sum(i.width + 6 for i in r) for r in rows), sum(max(i.height for i in r) + 6 for r in rows))); y = 0
for r in rows:
    x = 0
    for i in r: s.paste(i, (x, y)); x += i.width + 6
    y += max(i.height for i in r) + 6
s.save(out)
