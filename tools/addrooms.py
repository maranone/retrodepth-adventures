# Adds hand-made layers to room files: addrooms.py GAME < text.   "= 12 Main hall" starts a room; the lines after it are room file
# lines. They are placed before the "# Far away" part of an existing file, or make a new file. A room given twice is replaced.
import sys, os, re
g = sys.argv[1]; rooms = {}; cur = None
for l in sys.stdin.read().splitlines():
    m = re.match(r"= (\d+) ?(.*)", l)
    if m: cur = int(m[1]); rooms[cur] = [m[2], []]
    elif l.strip(): rooms[cur][1].append(l.rstrip())
for r, (name, L) in rooms.items():
    f = f"rooms/{g}/{r:03d}.room"; mark, end = "# Things in the room", "# (end of things)"
    old = open(f, encoding="utf-8").read().replace("\r\n", "\n") if os.path.exists(f) else f"# {name}\n"
    old = re.sub(re.escape(mark) + r".*?" + re.escape(end) + "\n", "", old, flags=re.S)
    block = "\n".join([mark, *L, end]) + "\n"; k = old.find("# Far away"); k = len(old) if k < 0 else k
    open(f, "w", encoding="utf-8", newline="\n").write(old[:k] + block + old[k:])
print(len(rooms), "rooms written")
