# Takes in depths that players have sent (the file from my-rooms/share, or the text of a message on our page):
#   python tools/take_depths.py FILE [--write]
# Without --write it only says what it would do. Everything is checked first: names of games and scenes, numbers, nothing else gets through.
# .depth lines are merged into rooms/<game>/<scene>.depth, later ones win; drawn cut-outs (cut, add, rub) keep their order.
# Whole .room files are put beside ours as .room.sent, to be compared by hand.
import os, re, sys
ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'rooms')
WORDS = set('horizon eye front base wall sky open indoors contour cast title thick round plain local painted bands tunnel layer poly around mask object keep drop'.split())
LINE = [re.compile(p) for p in (r'(cut) ([0-9a-f]{8}) (\d{1,3}(?:\.\d{1,4})?)((?: \d{1,5},\d{1,5}){3,2000})$', r'(add|rub) (cut [0-9a-f]{8}|layer \S{1,60} \d{1,3}|mask \d{1,3} \d{1,5},\d{1,5})((?: \d{1,5},\d{1,5}){3,2000})$', r'(layer) (\S{1,60}) (\d{1,3}) (\d{1,3}(?:\.\d{1,4})?)$', r'(mask) (\d{1,3}) (\d{1,5},\d{1,5}) (\d{1,3}(?:\.\d{1,4})?)$', r'(wall) (\d{1,3}(?:\.\d{1,4})?)$')]

def parse(text):
    if len(text) > 4_000_000: raise SystemExit('too large')
    out, now, bad = {}, None, []
    for no, line in enumerate(text.replace('\r', '').split('\n'), 1):
        line = line.strip()
        if line.startswith('== '):
            m = re.fullmatch(r'== ([a-z0-9]{1,20}|(?:ags|wme)-[a-z0-9]{1,40})/(\d{3,6})\.(depth|room)', line); now = None
            if not m or not (m[1].startswith(('ags-', 'wme-')) or os.path.isdir(os.path.join(ROOT, m[1]))): bad.append(f'line {no}: no such scene: {line[:80]!r}'); continue
            now = out.setdefault((m[1], m[2], m[3]), [])
        elif now is None or not line or line.startswith('#') or line.startswith('```'): continue
        else: now.append((no, line))
    r = {}
    for (game, room, kind), lines in out.items():
        good = []
        for no, line in lines:
            if kind == 'depth':
                m = next((m for m in (p.fullmatch(line) for p in LINE) if m), None)
                if not m or m[1] not in ('add', 'rub') and not .3 <= float(m[3 if m[1] == 'cut' else m.lastindex]) <= 6: bad.append(f'line {no}: {line[:80]!r}'); continue
            elif line.split()[0] not in WORDS or not re.fullmatch(r'[\w .,#:|+-]{1,20000}', line): bad.append(f'line {no}: {line[:80]!r}'); continue
            good.append(line)
        if good: r[game, room, kind] = good
    return r, bad

def key(line): p = line.split(); return line if p[0] in ('add', 'rub') else tuple(p[:2]) if p[0] == 'cut' else tuple(p[:-1])      # all but the depth
def short(line): return line if len(line) < 110 else line[:80] + f' ... ({line.count(",")} corners)'

def main():
    if len(sys.argv) < 2: raise SystemExit(__doc__ or 'take_depths.py FILE [--write]')
    write = '--write' in sys.argv; got, bad = parse(open(sys.argv[1], encoding='utf-8', errors='replace').read())
    for b in bad: print('refused,', b)
    for (game, room, kind), lines in sorted(got.items()):
        path = os.path.join(ROOT, game, f'{room}.{kind}')
        if kind == 'room': print(f'{game} {room}: a whole room file, {len(lines)} lines -> {path}.sent'); new = lines; path += '.sent'
        else:
            names = {}; ours = os.path.join(ROOT, game, f'{room}.room')
            if os.path.exists(ours):
                for l in open(ours, encoding='utf-8'):
                    if l.startswith('layer '): n = l.split()[1]; names[n] = names.get(n, 0) + 1
            for l in list(lines):
                p = l.split()
                if p[0] in ('add', 'rub'): p = p[1:]
                if p[0] == 'layer' and int(p[2]) > names.get(p[1], 0): print(f'refused, {game} {room}: we have no layer {p[1]} {p[2]}'); lines.remove(l)
            all_ = {}
            if os.path.exists(path):
                for l in open(path, encoding='utf-8'):
                    if l.strip() and l[0] != '#': all_[key(l)] = l.strip()
            for l in lines: was = all_.get(key(l)); all_[key(l)] = l; print(f'{game} {room}: {short(l)}' + (f'   (was {was.split()[2 if l.startswith("cut ") else -1]})' if was and was != l else ''))
            new = ['# Depths sent by players, see docs/ROOM_FILES.md'] + list(all_.values())
            if not all_: continue
        if write: os.makedirs(os.path.dirname(path), exist_ok=True); open(path, 'w', newline='\n', encoding='utf-8').write('\n'.join(new) + '\n')
    print(f'{len(got)} scenes, {len(bad)} lines refused, ' + ('written' if write else 'nothing written (--write does)')); return 1 if bad else 0
if __name__ == '__main__': sys.exit(main())
