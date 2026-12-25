"""Run every room of a game through the capture check (dump) and the 3D home-view check (view).
   python tools/check_game.py GAME [room...]      GAME = folder in gamedata/, output goes to output/GAME/"""
import sys, os, subprocess, re, glob, shutil, concurrent.futures as cf
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import sci_rooms
RIGHT = "--right" in sys.argv                # scrolled to the far side: results in GAME-right/
if RIGHT: sys.argv.remove("--right"); os.environ["RDS_CAM_RIGHT"] = "1"
g = sys.argv[1]; SCI = os.path.exists(f"gamedata/{g}/RESOURCE.MAP"); rooms = [int(r) for r in sys.argv[2:]] or ([r for r in sci_rooms.index(f"gamedata/{g}")[2] if 0 < r < 900] if SCI else 0) or range(1, 193 if g.startswith('ft') else 100 if g.startswith("comi") else 97 if g.startswith("sky") else 120); base = f"output/{g}"; out = base + ("-right" if RIGHT else ""); os.makedirs(out, exist_ok=True)
# A save made as soon as the player has control: rds_play --selftest writes it.
saves = lambda: [f for x in ("s01", "001") for f in glob.glob(f"{base}/play_data/*.{x}")]
GOB = g.startswith(("gob", "kyra", "sky"))                                 # starts any level without a saved game
if not GOB and not saves():
    with open(f"{base}/play.log", "w") as f: subprocess.run([os.path.abspath(os.environ.get("RDS_BIN","output/bin")+"/rds_play.exe"), f"gamedata/{g}", "--selftest", f"{base}/play"], stdout=f, stderr=f, timeout=90)
SAVE = saves(); print("save:", SAVE); os.environ["RDS_SLOT"] = "1"
if GOB: del os.environ["RDS_SLOT"]
if not SAVE and not GOB: sys.exit("the game never gave control to the player: see play.log")
def run(a, err):
    a = [os.path.abspath(a[0])] + a[1:]
    try: return subprocess.run(a, stdout=subprocess.PIPE, stderr=open(err, "w"), timeout=14, text=True, errors="replace").stdout
    except subprocess.TimeoutExpired: return "TIMEOUT"
def seed(d):
    os.makedirs(d, exist_ok=True)
    for f in SAVE: shutil.copy(f, d)
def one(r):
    seed(f"{out}/data_room{r:03d}"); seed(f"{out}/r{r:03d}_data")
    d = run([os.environ.get("RDS_BIN","output/bin")+"/rds_roomdump.exe", f"gamedata/{g}", out, str(r), "150" if SCI or g.startswith(("kyra", "sky")) else "90" if GOB else "12"], f"{out}/dump_{r:03d}.err")
    m = re.search(r"^ROOM \d+ \d.*$", d, re.M)
    if not m: return r, None, None
    v = run([os.environ.get("RDS_BIN","output/bin")+"/rds_view.exe", f"gamedata/{g}", *([] if GOB else ["--slot", "1"]), "--room", str(r), "--shot", f"{out}/r{r:03d}"], f"{out}/view_{r:03d}.err")
    w = re.search(r"^VIEW \d+ (?:3D|FLAT).*$", v, re.M); return r, m[0].strip(), w[0].strip() if w else "VIEW CRASH"
with cf.ThreadPoolExecutor(14 if SCI else 8) as x: R = list(x.map(one, rooms))
ok = [r for r in R if r[1]]
with open(f"{out}/check.txt", "w") as f:
    for r in ok: f.write(f"{r[1]}\n    {r[2]}\n")
n = lambda s, k: int(re.search(rf"\b{k}=(\d+)", s)[1]) if s and re.search(rf"\b{k}=(\d+)", s) else -1
print(g, "rooms:", len(ok), "| no such room or no picture:", [r[0] for r in R if not r[1]])
print("  capture wrong:", {r[0]: n(r[1], "wrong") for r in ok if n(r[1], "wrong")})
print("  3D:", sum(" 3D " in r[2] for r in ok), " flat:", [r[0] for r in ok if " FLAT " in r[2]], " view failed:", [r[0] for r in ok if "CRASH" in r[2]])
print("  home view wrong (background, characters):", {r[0]: (n(r[2], "wrong"), n(r[2], "wrong-on-actors")) for r in ok if n(r[2], "wrong") or n(r[2], "wrong-on-actors")})
