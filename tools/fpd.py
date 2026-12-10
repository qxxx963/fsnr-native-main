#!/usr/bin/env python3
"""FPD archive reader/extractor for Fate/stay night REMASTERED ("smash" engine).
Format (big endian):
  0x00 'FPD\\0'  0x04 u32 version  0x08 u64 count  0x10 u64 data_base  .. 0x38 header end
  index @0x38 (data_base-0x38 bytes), XOR'ed with 64KiB key table (key[i & 0xffff])
    count * {u64 name_off, u64 offset(rel data_base), u64 size, u64 raw_size(0=stored)}
    v>=2: rest is zlib-compressed NUL-terminated name table
  entry data XOR'ed with key[(pos within entry) & 0xffff]; if raw_size!=0, then zlib.
Key table: see genkeys.py
"""
import struct, zlib, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from keys import FPD_KEY
KEY = np.frombuffer(FPD_KEY, np.uint8)

def xor(buf, start=0):
    a = np.frombuffer(buf, np.uint8).copy()
    n = len(a)
    s0 = start & 0xffff
    k = np.resize(np.roll(KEY, -s0), n)
    return (a ^ k).tobytes()

class FPD:
    def __init__(self, path):
        self.path = path; self.f = open(path, 'rb')
        h = self.f.read(0x38)
        assert h[:4] == b'FPD\0', path
        self.version, = struct.unpack_from('>I', h, 4)
        self.count, self.base = struct.unpack_from('>QQ', h, 8)
        idx = xor(self.f.read(self.base - 0x38))
        names = idx[self.count * 32:]
        if self.version >= 2: names = zlib.decompress(names)
        self.entries = []
        for i in range(self.count):
            no, off, size, raw = struct.unpack_from('>4Q', idx, i * 32)
            nm = names[no:names.index(b'\0', no)].decode('utf-8', 'replace')
            self.entries.append((nm, off, size, raw))
    def read(self, e):
        return b''.join(self.stream(e))
    def stream(self, e, chunk=1 << 23):
        """yield decrypted (and decompressed) data in chunks; constant memory"""
        nm, off, size, raw = e
        self.f.seek(self.base + off)
        z = zlib.decompressobj() if raw else None
        pos = 0
        while pos < size:
            d = xor(self.f.read(min(chunk, size - pos)), pos)
            pos += len(d)
            yield z.decompress(d) if z else d
        if z: yield z.flush()
    def extract(self, e, path):
        with open(path, 'wb') as o:
            for c in self.stream(e): o.write(c)

if __name__ == '__main__':
    src = sys.argv[1]; out = sys.argv[2] if len(sys.argv) > 2 else None
    a = FPD(src)
    for e in a.entries:
        if out is None:
            print(f'{e[2]:>10} {e[3]:>10} {e[0]}'); continue
        p = os.path.join(out, e[0].lstrip('/'))
        os.makedirs(os.path.dirname(p) or '.', exist_ok=True)
        if os.path.exists(p) and os.path.getsize(p) == (e[3] or e[2]): continue
        a.extract(e, p)
    print(f'{src}: v{a.version} {a.count} entries', file=sys.stderr)
