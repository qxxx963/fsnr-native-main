#!/usr/bin/env python3
"""Derive the asset decryption tables from YOUR installed copy of Fate/stay night REMASTERED.

  python3 tools/genkeys.py <game_dir> [out=fsnr.keys]

Works on the original (SteamStub-protected) exe: only .rdata/.data are read, which SteamStub
leaves unencrypted. No game code or data is redistributed by this project; keys are generated
locally from the user's own files.

fsnr.keys layout (v2):
  'FSNRKEY2' | 65536 B FPD xor table | 1042 u32 BE epk blowfish table (P18+S1024)
             | 1042 u32 BE fcd blowfish table | 16384 B fcd md5 salt
"""
import sys, os, struct, hashlib

RVA_FPD_TABLE = 0xbce950   # 64 KiB static xor table (.data)
RVA_CRC_TABLE = 0x9f9f60   # crc32 table (.rdata)
RVA_BF_TABLE  = 0xa02ea0   # blowfish init table (.rdata), LE words
RVA_FPD_PASS  = 0x9e4670  # 32-char archive passphrase (.rdata)
EXE_NAME = "fsn2-win64vc14-release.exe"
DLL_NAME = "fzmedia-win64vc14-release-dynamic.dll"
RVA_FCD_BF   = 0x404d60    # fzmedia .rdata: blowfish init table for FCD audio
RVA_FCD_SALT = 0x41b030    # fzmedia .data: 16 KiB md5 salt

def pe_reader(data):
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    opt = struct.unpack_from('<H', data, pe + 20)[0]
    secs = []
    for i in range(nsec):
        o = pe + 24 + opt + 40 * i
        vs, va, rs, rp = struct.unpack_from('<IIII', data, o + 8)
        secs.append((va, max(vs, rs), rp, rs))
    def read(rva, n):
        for va, vs, rp, rs in secs:
            if va <= rva < va + vs:
                off = rva - va
                return data[rp + off: rp + off + n]
        raise ValueError(hex(rva))
    return read

def build(exe):
    read = pe_reader(open(exe, 'rb').read())
    crc = struct.unpack('<256I', read(RVA_CRC_TABLE, 1024))
    assert crc[1] == 0x77073096, 'crc table not found - unsupported game version'
    key = bytearray(read(RVA_FPD_TABLE, 0x10000))
    pw = read(RVA_FPD_PASS, 32)
    assert all(c in b'0123456789abcdef' for c in pw), 'passphrase not found - unsupported game version'
    for u in range(4096):
        t1 = crc[((u >> 24) & 0xff) ^ 0x41] ^ 0x8c0434
        a = (t1 >> 8) ^ crc[((u >> 16) ^ t1) & 0xff]
        a = (a >> 8) ^ crc[((u >> 8) ^ a) & 0xff]
        c = (~((a >> 8) ^ crc[(a ^ u) & 0xff])) & 0xffffffff
        h = hashlib.md5(pw + struct.pack('>I', c)).digest()
        for k in range(16): key[u * 16 + k] ^= h[k]
    bf = struct.unpack('<1042I', read(RVA_BF_TABLE, 1042 * 4))
    bf = [bswap(v) for v in bf]
    return bytes(key), bf

def bswap(v): return ((v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24)) & 0xffffffff

def build_fcd(dll):
    read = pe_reader(open(dll, 'rb').read())
    bf = [bswap(v) for v in struct.unpack('<1042I', read(RVA_FCD_BF, 1042 * 4))]
    salt = read(RVA_FCD_SALT, 0x4000)
    assert len(salt) == 0x4000
    return bf, salt

def selftest(game, key):
    f = open(os.path.join(game, 'boot.dat'), 'rb').read(0x60)
    idx = bytes(b ^ key[i] for i, b in enumerate(f[0x38:0x58]))
    no, off, size, raw = struct.unpack('>4Q', idx)
    return no == 0 and off == 0 and 0 < size < 1 << 30

if __name__ == '__main__':
    game = sys.argv[1]; out = sys.argv[2] if len(sys.argv) > 2 else 'fsnr.keys'
    key, bf = build(os.path.join(game, EXE_NAME))
    if not selftest(game, key): sys.exit('self-test failed: keys do not decrypt boot.dat')
    fbf, salt = build_fcd(os.path.join(game, DLL_NAME))
    with open(out, 'wb') as o:
        o.write(b'FSNRKEY2'); o.write(key); o.write(struct.pack('>1042I', *bf))
        o.write(struct.pack('>1042I', *fbf)); o.write(salt)
    print('wrote', out)
