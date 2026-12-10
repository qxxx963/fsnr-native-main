#!/usr/bin/env python3
"""extract named inner-pack assets from an extracted tree: getasset.py <extract dir> <outdir> name..."""
import sys, glob, os
root, out, names = sys.argv[1], sys.argv[2], [n.lower() for n in sys.argv[3:]]
idx = {}
order = ['pack10d', 'pack11d', 'pack12d', 'patch01d']
for pk in order:
    for f in glob.glob(f'{root}/{pk}/pack/fileinfo_*.txt'):
        for l in open(f, encoding='utf-8'):
            p = l.rstrip('\n').split('::')
            if len(p) < 5: continue
            idx[p[0].lower()] = (f'{root}/{pk}/pack/{p[2]}', int(p[3]), int(p[4]), p[1])
for n in names:
    if n not in idx: print('missing', n); continue
    dat, off, size, ext = idx[n]
    with open(dat, 'rb') as fh: fh.seek(off); b = fh.read(size)
    open(f'{out}/{n}.{ext}', 'wb').write(b); print(n, ext, size)
