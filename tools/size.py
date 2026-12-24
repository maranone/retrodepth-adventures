# How tall the hero really stands (picture height times depth) from the front to the back of every room: size.py GAME [room...]
# The game shrinks its picture, we put it further away. If both agree the real height is the same everywhere.
import sys, os, subprocess, glob, shutil, re, statistics as st, concurrent.futures as cf
g = sys.argv[1]; rooms = [int(r) for r in sys.argv[2:]] or [int(re.search(r"room(\d+)_clean", f)[1]) for f in sorted(glob.glob(f"output/{g}/room*_clean.png"))]
os.environ.update(RDS_WALK="1", RDS_SIZE="1", RDS_SLOT="1"); d = f"output/{g}/size"; os.makedirs(d, exist_ok=True); save = glob.glob(f"output/{g}/play_data/*.s01") + glob.glob(f"output/{g}/play_data/*.001")
def one(r):
    os.makedirs(f"{d}/w{r:03d}_data", exist_ok=True); [shutil.copy(f, f"{d}/w{r:03d}_data") for f in save]
    try: p = subprocess.run([os.path.abspath("output/bin/rds_view.exe"), f"gamedata/{g}", "--slot", "1", "--room", str(r), "--shot", f"{d}/w{r:03d}"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=40, text=True, errors="replace").stdout
    except subprocess.TimeoutExpired: p = ""
    return r, [(int(a), int(b), int(c), float(t)) for a, b, c, t in re.findall(r"SIZE \d+ row (-?\d+) scale (\d+) high (\d+) t ([\d.]+)", p)]
out = []
with cf.ThreadPoolExecutor(8) as x:
    for r, L in x.map(one, rooms):
        if len(L) < 4: continue
        near, far = min(L, key=lambda q: q[3]), max(L, key=lambda q: q[3])
        if far[3] / near[3] < 1.25: continue
        out.append((r, far[3] / near[3], near[1] / max(1, far[1]), far[1] * far[3] / (near[1] * near[3])))
print(f"{g}: {len(out)} rooms with room to walk back")
if out:
    print("  further away x%.2f, the game shrinks it x%.2f, real height at the back x%.2f (median)" % tuple(st.median(o[i] for o in out) for i in (1, 2, 3)))
    b = [o[3] for o in out]; print("  real height at the back: under x0.8 in %d rooms, x0.8-1.25 in %d, over x1.25 in %d, over x2 in %d" % (sum(v < .8 for v in b), sum(.8 <= v <= 1.25 for v in b), sum(v > 1.25 for v in b), sum(v > 2 for v in b)))
    for o in sorted(out, key=lambda o: o[3])[:4] + sorted(out, key=lambda o: o[3])[-6:]: print("   room %d: away x%.2f, shrinks x%.2f, real x%.2f" % o)
