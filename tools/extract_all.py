#!/usr/bin/env python3
"""Extract every FPD archive of YOUR Fate/stay night REMASTERED install, one folder per archive
(the layout tools/mkvita.py reads). Needs fsnr.keys (tools/genkeys.py) and ~8.5 GB free.

  python3 tools/extract_all.py "<game dir>" extract
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fpd import FPD

NAMES = ['boot.dat', 'smashboot.dat', 'pldep.dat', 'obb/pack00d.bin', 'obb/pack00m.bin', 'obb/pack01d.bin',
         'obb/pack10d.bin', 'obb/pack11d.bin', 'obb/pack12d.bin', 'obb/patch00d.bin', 'obb/patch00m.bin', 'obb/patch01d.bin']

def main():
    if len(sys.argv) != 3: sys.exit(__doc__)
    game, out = sys.argv[1:]
    for n in NAMES:
        src = os.path.join(game, n)
        if not os.path.exists(src) and n.startswith('obb/'): src = os.path.join(game, n[4:])   # flat layout
        if not os.path.exists(src): print('missing', src); continue
        dst = os.path.join(out, os.path.basename(n).rsplit('.', 1)[0])
        a = FPD(src)
        for i, e in enumerate(a.entries):
            p = os.path.join(dst, e[0].lstrip('/'))
            os.makedirs(os.path.dirname(p) or '.', exist_ok=True)
            if os.path.exists(p) and os.path.getsize(p) == (e[3] or e[2]): continue
            a.extract(e, p)
        print(f'{n}: {a.count} files -> {dst}', flush=True)

if __name__ == '__main__':
    main()
