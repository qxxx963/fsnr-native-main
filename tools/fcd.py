#!/usr/bin/env python3
"""FCD audio container -> Ogg Vorbis.
'FCD\\0' u16 ver(2) u16 nblocks u32 hdrsize, blocks of 16 bytes {u32 type, 12 bytes}
  type 1: loop {start, end, count}    type 2: 12-byte seed -> payload encrypted:
  key = MD5(seed + 16KiB salt from fzmedia.dll); modified Blowfish (see epk.py), ECB on BE words.
usage: fcd.py in.fcd out.ogg
"""
import sys, os, struct, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import epk
from keys import FCD_BF_TABLE, FCD_SALT

def decode(d):
    if d[:3] != b'FCD': return d
    hl = int.from_bytes(d[8:12], 'big'); nb = int.from_bytes(d[6:8], 'big')
    body = bytearray(d[hl:])
    for i in range(nb):
        t = int.from_bytes(d[12 + 16 * i:16 + 16 * i], 'big')
        if t == 2:
            seed = bytes(d[16 + 16 * i:28 + 16 * i])
            bf = epk.BF(hashlib.md5(seed + FCD_SALT).digest(), None, FCD_BF_TABLE)
            for o in range(0, len(body) - len(body) % 8, 8):
                l, r = struct.unpack_from('>II', body, o)
                struct.pack_into('>II', body, o, *bf.dec(l, r))
    return bytes(body)

if __name__ == '__main__':
    open(sys.argv[2], 'wb').write(decode(open(sys.argv[1], 'rb').read()))
