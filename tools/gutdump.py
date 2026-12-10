#!/usr/bin/env python3
"""Dump the node tree of a .gut GUI layout (XML) - analysis helper."""
import sys, xml.etree.ElementTree as ET
XSI = '{http://www.w3.org/2001/XMLSchema-instance}type'
def kids(n):
    out = []
    for tag in ('Children', 'Components'):
        c = n.find(tag)
        if c is not None: out += list(c)
    return out
def dump(n, d=0, maxd=99):
    if d > maxd: return
    p = n.find('Position'); s = n.find('Size')
    pos = (p.findtext('X'), p.findtext('Y')) if p is not None else ('', '')
    sz = (s.findtext('Width'), s.findtext('Height')) if s is not None else ('', '')
    extra = []
    for k in ('ImageAssetLabel', 'Tag', 'IsVisible', 'Opacity', 'DummyText', 'FilePath', 'ActionParam', 'Label', 'Reference'):
        v = n.findtext(k)
        if v: extra.append(f'{k}={v}')
    print('  ' * d + f'{n.tag}[{n.get(XSI) or ""}] {n.findtext("Name")} @{pos[0]},{pos[1]} {sz[0]}x{sz[1]} ' + ' '.join(extra))
    tl = n.find('TimeLine')
    if tl is not None and LABELS:
        ls = [f"{l.findtext('Name')}:{l.findtext('Frame')}" for l in tl.iter('LabelKeyFrame')]
        if ls: print('  ' * d + '   labels ' + ' '.join(ls))
    for c in kids(n): dump(c, d + 1, maxd)
LABELS = '-l' in sys.argv
if LABELS: sys.argv.remove('-l')
r = ET.parse(sys.argv[1]).getroot()
print('res', r.findtext('ResolutionWidth'), r.findtext('ResolutionHeight'))
for top in r:
    md = int(sys.argv[2]) if len(sys.argv) > 2 else 99
    if top.tag == 'Widgets':
        for w in top: dump(w, 0, md)
    elif top.tag in ('CommonWidget', 'RootWidget', 'Widget', 'Layers') or top.find('Children') is not None:
        dump(top, 0, md)
    else:
        print(top.tag, (top.text or '').strip()[:60])
