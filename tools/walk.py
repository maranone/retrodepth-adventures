# The hero on every walkable area of every room, compared with the original each time: walk.py GAME room...  (or no rooms: all of them)
# Prints the rooms where something is wrong, that is where the hero is hidden by the wrong things.
import sys, os, subprocess, glob, shutil, re, concurrent.futures as cf
g = sys.argv[1]; rooms = [int(r) for r in sys.argv[2:]] or [int(re.search(r"room(\d+)_clean", f)[1]) for f in sorted(glob.glob(f"output/{g}/room*_clean.png"))]
os.environ.update(RDS_WALK="1", RDS_SLOT="1"); d = f"output/{g}/walk"; os.makedirs(d, exist_ok=True); save = glob.glob(f"output/{g}/play_data/*.s01") + glob.glob(f"output/{g}/play_data/*.001")
def one(r):
    os.makedirs(f"{d}/w{r:03d}_data", exist_ok=True); [shutil.copy(f, f"{d}/w{r:03d}_data") for f in save]
    try: p = subprocess.run([os.path.abspath(os.environ.get("RDS_BIN", "output/bin") + "/rds_view.exe"), f"gamedata/{g}", *([] if g.startswith(("kyra", "sky")) else ["--slot", "1"]), "--room", str(r), "--shot", f"{d}/w{r:03d}"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=40, text=True, errors="replace").stdout
    except subprocess.TimeoutExpired: return f"room {r}: TIMEOUT"
    m = re.search(r"^WALK.*$", p, re.M); return m[0] if m else f"room {r}: nothing"
with cf.ThreadPoolExecutor(8) as x: L = list(x.map(one, rooms))
bad = [l for l in L if "wrong at 0," not in l]; print(f"{g}: {len(L)} rooms, {sum(int(re.search(r'at (\d+) places', l)[1]) for l in L if 'places' in l)} places, {len(bad)} rooms with something wrong"); print(*bad, sep="\n")
