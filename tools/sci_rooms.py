"""Lists the pictures and scripts of a Sierra game (SCI 0 to 1.1): python tools/sci_rooms.py GAMEFOLDER"""
import sys, struct, os
def index(folder):
    f = next(os.path.join(folder, n) for n in os.listdir(folder) if n.upper() == "RESOURCE.MAP"); d = open(f, "rb").read(); heads = []; p = 0
    if len(d) % 6 == 0 and d[-6:] == b"\xff" * 6:                            # older maps: one list, type and number in the same word
        e = {}; [e.setdefault(v >> 11, set()).add(v & 2047) for v in (struct.unpack_from("<H", d, q)[0] for q in range(0, len(d) - 5, 6)) if v != 0xFFFF]; return {t: sorted(n) for t, n in e.items()}
    while d[p] != 255: heads.append((d[p] & 127, struct.unpack_from("<H", d, p + 1)[0])); p += 3
    heads.append((255, struct.unpack_from("<H", d, p + 1)[0])); size = min(s for s in (5, 6) if all((b[1] - a[1]) % s == 0 for a, b in zip(heads, heads[1:])))
    return {t: [struct.unpack_from("<H", d, q)[0] for q in range(a, b, size)] for (t, a), (_, b) in zip(heads, heads[1:])}
if __name__ == "__main__":
    r = index(sys.argv[1]); print("pictures", len(r[1]), *r[1]); print("scripts", len(r[2]), *r[2])
