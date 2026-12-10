#!/usr/bin/env python3
"""EPK text database decryptor (Fate/stay night REMASTERED).
file = body + trailer(0x30): trailer[16:20]=BE u32 plain length, trailer[32:48]=MD5 of the body (+ salt)
body decrypted with a modified Blowfish (ECB, BE words), key = file basename without extension.
"""
import struct, hashlib, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from keys import BF_TABLE as SB
M32 = 0xffffffff

class BF:
    def __init__(self, key, P=None, S=None):
        S = S or SB; P = P or S[:18]   # tables come from fsnr.keys (tools/genkeys.py)
        m = [0] * 1044
        m[:18] = P
        n = 18
        for k in range(4):              # overlapping s-box fill (stride 4 words) - as in game
            for j in range(256):
                m[0x12 + 4 * k + j] = S[n]; n += 1
        L = len(key); i = 0
        for p in range(18):
            w = 0
            for _ in range(4):
                w = (w << 8) | key[i]; i = i + 1 if i + 1 < L else 0
            m[p] ^= w
        self.m = m
        l = r = 0
        for p in range(0, 18, 2):
            l, r = self.enc(l, r); m[p], m[p + 1] = l, r
        for k in range(4):
            for j in range(128):
                l, r = self.enc(l, r)
                m[0x12 + 4 * k + 2 * j] = l; m[0x13 + 4 * k + 2 * j] = r
    def F(self, x):
        m = self.m
        return (((m[0x12 + (x >> 24)] + m[0x16 + ((x >> 16) & 0xff)]) & M32) ^ m[0x1a + ((x >> 8) & 0xff)] ^ m[0x1e + (x & 0xff)])
    def enc(self, l, r):
        m = self.m
        for i in range(16):
            l ^= m[i]; r ^= self.F(l); l, r = r, l
        l, r = r, l
        return l ^ m[17], r ^ m[16]
    def dec(self, l, r):
        m = self.m
        for i in range(17, 1, -1):
            l ^= m[i]; r ^= self.F(l); l, r = r, l
        l, r = r, l
        return l ^ m[0], r ^ m[1]

def decrypt(name, data):
    body, tr = data[:-0x30], data[-0x30:]
    plen, = struct.unpack_from('>I', tr, 16)
    bf = BF(name.encode()); out = bytearray(body); n = len(body)
    for o in range(0, n - n % 8, 8):
        l, r = struct.unpack_from('>II', out, o)
        struct.pack_into('>II', out, o, *bf.dec(l, r))
    if n % 8:  # tail: bytes as BE integer, low32=l, high32=r  (game quirk)
        s = n - n % 8; v = int.from_bytes(out[s:], 'big')
        l, r = bf.dec(v & M32, v >> 32)
        # quirk: the game discards the decrypted tail and writes back the original bytes
        out[s:] = v.to_bytes(n - s, 'big')
    return bytes(out[:plen])

if __name__ == '__main__':
    for p in sys.argv[1:]:
        nm = os.path.splitext(os.path.basename(p))[0]
        sys.stdout.buffer.write(decrypt(nm, open(p, 'rb').read()))
